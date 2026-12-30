// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <array>
#include <map>
#include <memory>
#include <catch2/catch_test_macros.hpp>
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/ipc.h"
#include "core/hle/kernel/hle_ipc.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/process.h"
#include "core/hle/service/am/am_app.h"
#include "core/hle/service/am/am_sys.h"
#include "core/hle/service/am/data_title_tickets.h"
#include "core/hle/service/am/item_rights.h"

TEST_CASE("AM data title ticket lookup", "[core][am]") {
    constexpr u64 dlc = 0x0004008C00153500ULL;
    constexpr u64 license = 0x0004000D00153500ULL;
    CHECK(Service::AM::IsDataTitleId(dlc));
    CHECK(Service::AM::IsDataTitleId(license));
    CHECK_FALSE(Service::AM::IsDataTitleId(0x0004000000153500ULL));
    CHECK_FALSE(Service::AM::IsDataTitleId(0x0005000D00153500ULL));
    const std::multimap<u64, u64> tickets{{dlc, 1}, {dlc, 2}, {license, 3}};
    CHECK(Service::AM::CountDataTitleTickets(tickets, dlc) == 2);
    CHECK(Service::AM::CountDataTitleTickets(tickets, license) == 1);
    CHECK(Service::AM::CountDataTitleTickets(tickets, dlc + 1) == 0);
}

TEST_CASE("AM data ticket count rejects other title categories", "[core][am]") {
    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    auto process = kernel.CreateProcess(kernel.CreateCodeSet("", 0));
    const std::array<std::shared_ptr<Service::AM::Module::Interface>, 2> services{
        std::make_shared<Service::AM::AM_APP>(nullptr),
        std::make_shared<Service::AM::AM_SYS>(nullptr),
    };
    for (const auto& service : services) {
        auto [server, client] = kernel.CreateSessionPair();
        Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
        const u32_le request[]{IPC::MakeHeader(0x1006, 2, 0), 0x00153500, 0x00040000};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);
        std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH> response{};
        REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *process) == ResultSuccess);
        CHECK(response[0] == IPC::MakeHeader(0x1006, 2, 0));
        CHECK(response[1] == 0xE0E0803C);
        CHECK(response[2] == 0);
    }
}

TEST_CASE("AM DLC use approximates running parent titles", "[core][am]") {
    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    const auto caller = kernel.CreateProcess(kernel.CreateCodeSet("caller", 0));
    const auto home = kernel.CreateProcess(kernel.CreateCodeSet("home", 0x0004003000008F02ULL));
    const auto game = kernel.CreateProcess(kernel.CreateCodeSet("game", 0x0004000020153500ULL));
    const auto module = kernel.CreateProcess(kernel.CreateCodeSet("module", 0x0004013000008F02ULL));
    home->status = Kernel::ProcessStatus::Running;
    game->status = Kernel::ProcessStatus::Running;
    module->status = Kernel::ProcessStatus::Running;

    const std::array<std::shared_ptr<Service::AM::Module::Interface>, 2> services{
        std::make_shared<Service::AM::AM_APP>(nullptr),
        std::make_shared<Service::AM::AM_SYS>(nullptr),
    };
    for (const auto& service : services) {
        const auto check = [&](u32 media_type, u64 title_id, u32 expected_result,
                               u32 expected_use) {
            auto [server, client] = kernel.CreateSessionPair();
            Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
            const u32_le request[]{IPC::MakeHeader(0x1009, 3, 0), media_type,
                                   static_cast<u32>(title_id), static_cast<u32>(title_id >> 32)};
            REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, caller) == ResultSuccess);
            service->HandleSyncRequest(ctx);
            std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH> response{};
            REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *caller) == ResultSuccess);
            CHECK(response[0] == IPC::MakeHeader(0x1009, 2, 0));
            CHECK(response[1] == expected_result);
            CHECK(response[2] == expected_use);
        };

        check(1, 0x0004008C00008F08ULL, 0, 1);
        check(1, 0x0004008C00153500ULL, 0, 1);
        check(0x101, 0x0004008C00153500ULL, 0, 1);
        check(1, 0x0004008C00153600ULL, 0, 0);
        check(1, 0x0004000D00153500ULL, 0xE0E0803C, 0);
        check(3, 0x0004008C00153500ULL,
              Result(ErrorDescription::InvalidEnumValue, ErrorModule::AM,
                     ErrorSummary::InvalidArgument, ErrorLevel::Usage)
                  .raw,
              0);
        home->status = Kernel::ProcessStatus::Exited;
        check(1, 0x0004008C00008F08ULL, 0, 0);
        home->status = Kernel::ProcessStatus::Running;
        game->status = Kernel::ProcessStatus::Created;
        check(1, 0x0004008C00153500ULL, 0, 0);
        game->status = Kernel::ProcessStatus::Running;
    }
}

TEST_CASE("AM limited resource rights paging", "[core][am]") {
    std::array<u8, 88> index{};
    index[1] = 1;
    index[3] = 20;
    index[7] = 88;
    index[11] = 20;
    index[13] = 1;
    index[15] = 20;
    index[23] = 40;
    index[27] = 2;
    index[31] = 24;
    index[35] = 48;
    index[37] = 6;
    index[64] = 0x12;
    index[65] = 0x34;
    index[66] = 0x56;
    index[67] = 0x78;
    index[68] = 0xAB;
    index[84] = 0x01;
    index[85] = 0x02;
    index[86] = 0x03;
    index[87] = 0x04;

    Service::AM::ItemRightsPage page;
    REQUIRE(Service::AM::ReadItemRights(index, 6, 1, 24, page));
    CHECK(page.total == 2);
    CHECK(page.written == 1);
    REQUIRE(page.records.size() == 24);
    CHECK(page.records[0] == 0x78);
    CHECK(page.records[3] == 0x12);
    CHECK(page.records[4] == 0xAB);
    CHECK(page.records[20] == 0x04);
    CHECK(page.records[23] == 0x01);
    REQUIRE(Service::AM::ReadItemRights(index, 6, 2, 24, page));
    CHECK(page.total == 2);
    CHECK(page.written == 0);
    CHECK(page.records.empty());
    REQUIRE(Service::AM::ReadItemRights(index, 1, 0, 20, page));
    CHECK(page.total == 0);
    CHECK_FALSE(Service::AM::ReadItemRights(index, 6, 0, 23, page));
    index[39] = 1;
    CHECK(Service::AM::ReadItemRights(index, 6, 0, 24, page));
    index[38] = 1;
    CHECK_FALSE(Service::AM::ReadItemRights(index, 6, 0, 24, page));
    CHECK(Service::AM::ReadItemRights(index, 6, 0, 0, page));
    CHECK(page.total == 0);
    CHECK(page.written == 0);
}

TEST_CASE("AM item rights empty section list", "[core][am]") {
    std::array<u8, 20> index{};
    index[1] = 1;
    index[3] = 20;
    index[7] = 20;
    Service::AM::ItemRightsPage page;
    REQUIRE(Service::AM::ReadItemRights(index, 6, 0, 24, page));
    CHECK(page.total == 0);
    CHECK(page.written == 0);
    CHECK(page.records.empty());
}
