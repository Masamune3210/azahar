// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <array>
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

TEST_CASE("AM external title database availability", "[core][am]") {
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
        const u32_le request[]{IPC::MakeHeader(0x100A, 0, 0)};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);

        std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH> response{};
        REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *process) == ResultSuccess);
        CHECK(response[0] == IPC::MakeHeader(0x100A, 2, 0));
        CHECK(response[1] == ResultSuccess.raw);
        CHECK(response[2] == 1);
    }

    auto [server, client] = kernel.CreateSessionPair();
    Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
    const u32_le request[]{IPC::MakeHeader(0x19, 1, 0), 1};
    REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, process) == ResultSuccess);
    services[1]->HandleSyncRequest(ctx);
    std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH> response{};
    REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *process) == ResultSuccess);
    CHECK(response[0] == IPC::MakeHeader(0x19, 2, 0));
    CHECK(response[1] == ResultSuccess.raw);
    CHECK(response[2] == 1);

    for (const u32 media_type : {0U, 2U, 0xFFU}) {
        auto [invalid_server, invalid_client] = kernel.CreateSessionPair();
        Kernel::HLERequestContext invalid_ctx(kernel, std::move(invalid_server), nullptr);
        const u32_le invalid_request[]{IPC::MakeHeader(0x19, 1, 0), media_type};
        REQUIRE(invalid_ctx.PopulateFromIncomingCommandBuffer(invalid_request, process) ==
                ResultSuccess);
        services[1]->HandleSyncRequest(invalid_ctx);
        std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH> invalid_response{};
        REQUIRE(invalid_ctx.WriteToOutgoingCommandBuffer(invalid_response.data(), *process) ==
                ResultSuccess);
        CHECK(invalid_response[0] == IPC::MakeHeader(0x19, 2, 0));
        CHECK(invalid_response[1] == 0xD8C0801E);
        CHECK(invalid_response[2] == 0);
    }
}
