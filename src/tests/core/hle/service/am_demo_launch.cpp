// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <stdexcept>
#include <vector>
#include <catch2/catch_test_macros.hpp>
#include "common/file_util.h"
#include "core/core.h"
#include "core/core_timing.h"
#include "core/file_sys/archive_systemsavedata.h"
#include "core/hle/ipc.h"
#include "core/hle/kernel/hle_ipc.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/process.h"
#include "core/hle/service/am/am_net.h"
#include "core/hle/service/am/am_sys.h"
#include "core/hle/service/am/am_u.h"
#include "core/hle/service/am/demo_launch_info.h"

namespace {

class TemporaryNand {
public:
    TemporaryNand() : previous(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir)) {
        std::random_device random;
        for (int attempt = 0; attempt < 100; ++attempt) {
            path = std::filesystem::temp_directory_path() /
                   ("azahar-am-demo-" + std::to_string(random()));
            if (std::filesystem::create_directory(path)) {
                FileUtil::UpdateUserPath(FileUtil::UserPath::NANDDir, path.string() + "/");
                return;
            }
        }
        throw std::runtime_error("Could not create temporary AM NAND directory");
    }

    ~TemporaryNand() {
        FileUtil::UpdateUserPath(FileUtil::UserPath::NANDDir, previous);
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

private:
    std::string previous;
    std::filesystem::path path;
};

} // namespace

TEST_CASE("AM demo launch database lookup", "[core][am]") {
    std::vector<u8> database(0x10008, 0);
    database[6] = 3;
    const std::array<u8, 24> entries{
        0x78, 0x56, 0x34, 0x12, 0x04, 0x00, 0x00, 0x00, 0x21, 0x43, 0x65, 0x87,
        0x04, 0x00, 0x01, 0x00, 0x78, 0x56, 0x34, 0x12, 0x04, 0x00, 0x00, 0x00,
    };
    std::copy(entries.begin(), entries.end(), database.begin() + 8);
    database[0x8008] = 25;
    database[0x8010] = 12;
    database[0x8018] = 9;
    const std::array<u64_le, 4> ids{0x0004000412345678ULL, 0x0004000487654321ULL,
                                    0xabcd000412345678ULL, 0x0004000400000000ULL};
    std::vector<Service::AM::DemoLaunchInfo> infos;
    REQUIRE(Service::AM::ReadDemoLaunchInfos(database, ids, infos));
    REQUIRE(infos.size() == ids.size());
    CHECK(infos[0][0] == 8);
    CHECK(infos[0][1] == 9);
    CHECK(infos[2] == infos[0]);
    CHECK(infos[1] == Service::AM::DemoLaunchInfo{});
    CHECK(infos[3] == Service::AM::DemoLaunchInfo{});
    CHECK(std::all_of(infos[0].begin() + 2, infos[0].end(), [](u8 b) { return b == 0; }));

    SECTION("empty database produces zero records") {
        database[6] = 0;
        REQUIRE(Service::AM::ReadDemoLaunchInfos(database, ids, infos));
        CHECK(std::all_of(infos.begin(), infos.end(),
                          [](const auto& info) { return info == Service::AM::DemoLaunchInfo{}; }));
    }
    SECTION("rejects truncated records") {
        database.resize(0x801f);
        CHECK_FALSE(Service::AM::ReadDemoLaunchInfos(database, ids, infos));
    }
    SECTION("rejects excessive entry counts") {
        database[6] = 1;
        database[7] = 0x10;
        CHECK_FALSE(Service::AM::ReadDemoLaunchInfos(database, ids, infos));
    }
    SECTION("rejects a truncated header") {
        database.resize(7);
        CHECK_FALSE(Service::AM::ReadDemoLaunchInfos(database, ids, infos));
    }
}

TEST_CASE("AM demo launch infos IPC", "[core][am]") {
    TemporaryNand nand;
    const auto root = FileSys::GetSystemSaveDataPath(
        FileSys::GetSystemSaveDataContainerPath(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir)),
        FileSys::ConstructSystemSaveDataBinaryPath(0, 0x00010015));
    std::filesystem::create_directories(root);
    std::vector<u8> database(0x10008, 0);
    database[6] = 1;
    const std::array<u8, 8> entry{0x78, 0x56, 0x34, 0x12, 0x04, 0x00, 0x00, 0x00};
    std::copy(entry.begin(), entry.end(), database.begin() + 8);
    database[0x8008] = 17;
    {
        std::ofstream file(root + "database.bin", std::ios::binary);
        REQUIRE(file.is_open());
        file.write(reinterpret_cast<const char*>(database.data()), database.size());
        REQUIRE(file.good());
    }

    enum class DatabaseCase { Valid, Missing, Malformed, NotFile };
    DatabaseCase database_case = DatabaseCase::Valid;
    SECTION("matching database") {}
    SECTION("missing database") {
        REQUIRE(std::filesystem::remove(root + "database.bin"));
        database_case = DatabaseCase::Missing;
    }
    SECTION("malformed database") {
        std::filesystem::resize_file(root + "database.bin", 7);
        database_case = DatabaseCase::Malformed;
    }
    SECTION("database path is a directory") {
        REQUIRE(std::filesystem::remove(root + "database.bin"));
        REQUIRE(std::filesystem::create_directory(root + "database.bin"));
        database_case = DatabaseCase::NotFile;
    }

    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    auto process = kernel.CreateProcess(kernel.CreateCodeSet("", 0));
    auto mem = std::make_shared<BufferMem>(Memory::CITRA_PAGE_SIZE);
    MemoryRef buffer{mem};
    constexpr VAddr address = 0x10000000;
    REQUIRE(process->vm_manager
                .MapBackingMemory(address, buffer, static_cast<u32>(buffer.GetSize()),
                                  Kernel::MemoryState::Private)
                .Code() == ResultSuccess);
    const std::array<std::shared_ptr<Service::AM::Module::Interface>, 3> services{
        std::make_shared<Service::AM::AM_U>(nullptr),
        std::make_shared<Service::AM::AM_SYS>(nullptr),
        std::make_shared<Service::AM::AM_NET>(nullptr),
    };
    for (const auto& service : services) {
        std::fill(buffer.GetPtr(), buffer.GetPtr() + buffer.GetSize(), 0xab);
        const u64_le id = 0x0004000412345678ULL;
        std::memcpy(buffer.GetPtr(), &id, sizeof(id));
        auto [server, client] = kernel.CreateSessionPair();
        Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
        const u32_le request[]{IPC::MakeHeader(0x27, 1, 4),       1,
                               IPC::MappedBufferDesc(8, IPC::R),  address,
                               IPC::MappedBufferDesc(16, IPC::W), address + 32};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);
        std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH> response{};
        REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *process) == ResultSuccess);
        CHECK(response[0] == IPC::MakeHeader(0x27, 1, 4));
        const Result invalid_database(ErrorDescription::InvalidSize, ErrorModule::AM,
                                      ErrorSummary::InvalidState, ErrorLevel::Permanent);
        const bool invalid =
            database_case == DatabaseCase::Malformed || database_case == DatabaseCase::NotFile;
        CHECK(response[1] == (invalid ? invalid_database.raw : ResultSuccess.raw));
        CHECK(response[2] == request[2]);
        CHECK(response[3] == address);
        CHECK(response[4] == request[4]);
        CHECK(response[5] == address + 32);
        if (database_case == DatabaseCase::Valid) {
            CHECK(buffer.GetPtr()[32] == 8);
            CHECK(buffer.GetPtr()[33] == 17);
            CHECK(std::all_of(buffer.GetPtr() + 34, buffer.GetPtr() + 48,
                              [](u8 value) { return value == 0; }));
        } else {
            const u8 expected = database_case == DatabaseCase::Missing ? 0 : 0xab;
            CHECK(std::all_of(buffer.GetPtr() + 32, buffer.GetPtr() + 48,
                              [expected](u8 value) { return value == expected; }));
        }
        CHECK(buffer.GetPtr()[48] == 0xab);

        for (const auto& sizes : {std::array<u32, 2>{8, 32}, std::array<u32, 2>{16, 16}}) {
            auto [invalid_server, invalid_client] = kernel.CreateSessionPair();
            Kernel::HLERequestContext invalid_ctx(kernel, std::move(invalid_server), nullptr);
            const u32_le invalid_request[]{IPC::MakeHeader(0x27, 1, 4),
                                           2,
                                           IPC::MappedBufferDesc(sizes[0], IPC::R),
                                           address,
                                           IPC::MappedBufferDesc(sizes[1], IPC::W),
                                           address + 32};
            REQUIRE(invalid_ctx.PopulateFromIncomingCommandBuffer(invalid_request, process) ==
                    ResultSuccess);
            service->HandleSyncRequest(invalid_ctx);
            CHECK(invalid_ctx.CommandBuffer()[0] == IPC::MakeHeader(0x27, 1, 0));
            CHECK(invalid_ctx.CommandBuffer()[1] == IPC::ResultInvalidBufferDescriptor.raw);
        }
    }
    REQUIRE(process->vm_manager.UnmapRange(address, static_cast<u32>(buffer.GetSize())) ==
            ResultSuccess);
}
