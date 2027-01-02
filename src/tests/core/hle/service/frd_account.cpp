// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/file_util.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/file_sys/archive_systemsavedata.h"
#include "core/hle/ipc.h"
#include "core/hle/kernel/hle_ipc.h"
#include "core/hle/service/frd/frd.h"
#include "tests/common/configured_user_paths.h"

namespace {

class TemporaryDirectory {
public:
    TemporaryDirectory() {
        std::random_device random;
        for (int attempt = 0; attempt < 100; ++attempt) {
            path = std::filesystem::temp_directory_path() /
                   ("azahar-frd-test-" + std::to_string(random()));
            if (std::filesystem::create_directory(path)) {
                return;
            }
        }
        throw std::runtime_error("Could not create FRD test directory");
    }

    ~TemporaryDirectory() {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    std::filesystem::path path;
};

void WriteFile(const std::filesystem::path& path, const std::vector<u8>& bytes) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    REQUIRE(file.is_open());
    file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    REQUIRE(file.good());
}

std::vector<u8> MakeFile(const std::array<u8, 4>& magic, std::size_t size) {
    std::vector<u8> bytes(size, 0);
    std::copy(magic.begin(), magic.end(), bytes.begin());
    bytes[4] = 0x21;
    bytes[5] = 0x10;
    bytes[6] = 0x10;
    bytes[7] = 0x20;
    return bytes;
}

class TestInterface : public Service::FRD::Module::Interface {
public:
    using Interface::GetMyFriendKey;
    using Interface::GetMyLocalAccountId;
    using Interface::Interface;
};

class ScopedNandPath {
public:
    explicit ScopedNandPath(const std::string& path)
        : previous(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir)) {
        FileUtil::UpdateUserPath(FileUtil::UserPath::NANDDir, path);
    }

    ~ScopedNandPath() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::NANDDir, previous);
    }

private:
    std::string previous;
};

} // namespace

TEST_CASE("FRD reads existing account data", "[core][frd]") {
    TemporaryDirectory temp;
    auto config = MakeFile({'F', 'P', 'C', 'F'}, 0x11);
    config[8] = 0xa5;
    config[0x10] = 2;
    auto account = MakeFile({'F', 'P', 'A', 'C'}, 0x58);
    account[8] = 0x5a;
    account[0x10] = 9;
    account[0x11] = 0x42;
    account[0x12] = 0x43;
    account[0x13] = 0x44;
    const std::array<u8, 12> key_bytes{0x78, 0x56, 0x34, 0x12, 0xef, 0xcd,
                                       0xab, 0x89, 0x67, 0x45, 0x23, 0x01};
    std::copy(key_bytes.begin(), key_bytes.end(), account.begin() + 0x14);
    const auto config_path = temp.path / "config";
    const auto account_path = temp.path / "2" / "account";

    SECTION("reads the selected account without requiring auxiliary files") {
        WriteFile(config_path, config);
        WriteFile(account_path, account);
        const auto loaded = Service::FRD::ReadSavedAccount(temp.path.string());
        REQUIRE(loaded);
        CHECK(loaded->id == 2);
        CHECK(loaded->key.friend_id == 0x12345678);
        CHECK(loaded->key.unknown == 0);
        CHECK(loaded->key.friend_code == 0x0123456789abcdefULL);
        std::ifstream input(account_path, std::ios::binary);
        const std::vector<u8> after{std::istreambuf_iterator<char>(input), {}};
        CHECK(after == account);
        std::ifstream config_input(config_path, std::ios::binary);
        const std::vector<u8> config_after{std::istreambuf_iterator<char>(config_input), {}};
        CHECK(config_after == config);
        CHECK_FALSE(std::filesystem::exists(temp.path / "2" / "mydata"));
        CHECK_FALSE(std::filesystem::exists(temp.path / "2" / "friendlist"));
    }

    SECTION("defaults to account one when configuration is absent or invalid") {
        const auto first_account_path = temp.path / "1" / "account";
        WriteFile(first_account_path, account);
        auto loaded = Service::FRD::ReadSavedAccount(temp.path.string());
        REQUIRE(loaded);
        CHECK(loaded->id == 1);
        config[0] = 'X';
        WriteFile(config_path, config);
        loaded = Service::FRD::ReadSavedAccount(temp.path.string());
        REQUIRE(loaded);
        CHECK(loaded->id == 1);
    }

    SECTION("rejects no active account") {
        config[0x10] = 0;
        WriteFile(config_path, config);
        const auto loaded = Service::FRD::ReadSavedAccount(temp.path.string());
        REQUIRE_FALSE(loaded);
        CHECK(loaded.Code().raw == 0xc8a0c4ee);
    }

    SECTION("rejects absent, truncated, or invalid account files") {
        WriteFile(config_path, config);
        auto loaded = Service::FRD::ReadSavedAccount(temp.path.string());
        REQUIRE_FALSE(loaded);
        CHECK(loaded.Code().raw == 0xc8a0c4ee);
        account.resize(0x57);
        WriteFile(account_path, account);
        REQUIRE_FALSE(Service::FRD::ReadSavedAccount(temp.path.string()));
        account.resize(0x58);
        account[4] = 0;
        WriteFile(account_path, account);
        REQUIRE_FALSE(Service::FRD::ReadSavedAccount(temp.path.string()));
        CHECK(std::filesystem::file_size(account_path) == account.size());
    }
}

TEST_CASE("FRD account IPC responses", "[core][frd]") {
    Tests::InitializeConfiguredUserPaths();
    const auto original = FileUtil::GetUserPath(FileUtil::UserPath::NANDDir);
    if (!std::filesystem::is_directory(original)) {
        SKIP("The original NAND path is not a directory and cannot be restored");
    }
    TemporaryDirectory temp;
    ScopedNandPath nand_path(temp.path.string());
    const auto root = std::filesystem::path(FileSys::GetSystemSaveDataPath(
        FileSys::GetSystemSaveDataContainerPath(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir)),
        FileSys::ConstructSystemSaveDataBinaryPath(0, 0x00010032)));
    auto config = MakeFile({'F', 'P', 'C', 'F'}, 0x11);
    config[0x10] = 2;
    auto account = MakeFile({'F', 'P', 'A', 'C'}, 0x58);
    account[0x14] = 0x78;
    account[0x15] = 0x56;
    account[0x16] = 0x34;
    account[0x17] = 0x12;
    account[0x18] = 0xef;
    account[0x1f] = 0x01;
    WriteFile(root / "config", config);
    WriteFile(root / "2" / "account", account);

    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    auto [server, client] = kernel.CreateSessionPair();
    Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
    TestInterface service(std::make_shared<Service::FRD::Module>(system), "frd:test", 1);

    ctx.CommandBuffer()[0] = IPC::MakeHeader(5, 0, 0);
    service.GetMyFriendKey(ctx);
    CHECK(ctx.CommandBuffer()[0] == IPC::MakeHeader(5, 5, 0));
    CHECK(ctx.CommandBuffer()[1] == 0);
    CHECK(ctx.CommandBuffer()[2] == 0x12345678);
    CHECK(ctx.CommandBuffer()[3] == 0);
    CHECK(ctx.CommandBuffer()[4] == 0x000000ef);
    CHECK(ctx.CommandBuffer()[5] == 0x01000000);

    ctx.CommandBuffer()[0] = IPC::MakeHeader(0x0b, 0, 0);
    service.GetMyLocalAccountId(ctx);
    CHECK(ctx.CommandBuffer()[0] == IPC::MakeHeader(0x0b, 2, 0));
    CHECK(ctx.CommandBuffer()[1] == 0);
    CHECK(ctx.CommandBuffer()[2] == 2);

    account[0x14] = 0x99;
    WriteFile(root / "1" / "account", account);
    config[0x10] = 1;
    WriteFile(root / "config", config);
    ctx.CommandBuffer()[0] = IPC::MakeHeader(5, 0, 0);
    service.GetMyFriendKey(ctx);
    CHECK(ctx.CommandBuffer()[1] == 0);
    CHECK(ctx.CommandBuffer()[2] == 0x12345699);
    ctx.CommandBuffer()[0] = IPC::MakeHeader(0x0b, 0, 0);
    service.GetMyLocalAccountId(ctx);
    CHECK(ctx.CommandBuffer()[1] == 0);
    CHECK(ctx.CommandBuffer()[2] == 1);

    config[0x10] = 0;
    WriteFile(root / "config", config);
    ctx.CommandBuffer()[0] = IPC::MakeHeader(5, 0, 0);
    service.GetMyFriendKey(ctx);
    CHECK(ctx.CommandBuffer()[0] == IPC::MakeHeader(5, 1, 0));
    CHECK(ctx.CommandBuffer()[1] == 0xc8a0c4ee);
    ctx.CommandBuffer()[0] = IPC::MakeHeader(0x0b, 0, 0);
    service.GetMyLocalAccountId(ctx);
    CHECK(ctx.CommandBuffer()[0] == IPC::MakeHeader(0x0b, 1, 0));
    CHECK(ctx.CommandBuffer()[1] == 0xc8a0c4ee);
}
