// Copyright 2027 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <memory>
#include <catch2/catch_test_macros.hpp>
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/ipc.h"
#include "core/hle/kernel/hle_ipc.h"
#include "core/hle/kernel/process.h"
#include "core/hle/kernel/thread.h"
#include "core/hle/service/ndm/ndm_u.h"

TEST_CASE("NDM exclusive state tracks process ownership and locks", "[core][ndm]") {
    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    auto process = kernel.CreateProcess(kernel.CreateCodeSet("ndm", 1));
    auto thread = std::make_shared<Kernel::Thread>(kernel, 0);
    thread->owner_process = process;
    auto [server1, client1] = kernel.CreateSessionPair();
    auto [server2, client2] = kernel.CreateSessionPair();
    Kernel::HLERequestContext ctx1(kernel, server1, thread);
    Kernel::HLERequestContext ctx2(kernel, server2, thread);
    auto service = std::make_shared<Service::NDM::NDM_U>();
    service->ClientConnected(server1);
    service->ClientConnected(server2);

    const auto pid_request = [&](Kernel::HLERequestContext& ctx, u16 command, u32 pid,
                                 u32 state = 0) {
        const u32 normal = command == 1 ? 1 : 0;
        auto* const buffer = ctx.CommandBuffer();
        buffer[0] = IPC::MakeHeader(command, normal, 2);
        if (normal != 0) {
            buffer[1] = state;
        }
        buffer[1 + normal] = 0x20;
        buffer[2 + normal] = pid;
        service->HandleSyncRequest(ctx);
        return buffer[1];
    };
    const auto query = [&](u16 command, u32 argument = 0) {
        auto* const buffer = ctx1.CommandBuffer();
        buffer[0] = IPC::MakeHeader(command, command == 3 || command == 0x0F ? 0 : 1, 0);
        buffer[1] = argument;
        service->HandleSyncRequest(ctx1);
        REQUIRE(buffer[1] == 0);
        return buffer[2];
    };
    const auto total_count = [&](u32 daemon) {
        query(0x0E, daemon);
        return ctx1.CommandBuffer()[3];
    };

    CHECK(pid_request(ctx1, 5, 10) == 0xC8A0680B);
    CHECK(pid_request(ctx1, 1, 10, 0) == 0xD8E06BED);
    REQUIRE(pid_request(ctx1, 1, 10, 1) == 0);
    CHECK(query(3) == 1);
    CHECK(query(0x0D, 0) == 3);
    CHECK(total_count(0) == 1);
    CHECK(pid_request(ctx1, 1, 10, 2) == 0xC8A06811);
    CHECK(pid_request(ctx2, 2, 20) == 0xC8A06810);

    REQUIRE(pid_request(ctx1, 4, 10) == 0);
    REQUIRE(pid_request(ctx1, 4, 10) == 0);
    CHECK(pid_request(ctx2, 4, 20) == 0xC8A0680A);
    CHECK(pid_request(ctx2, 1, 20, 3) == 0xC8A0680A);
    REQUIRE(pid_request(ctx1, 5, 10) == 0);
    CHECK(pid_request(ctx2, 1, 20, 3) == 0xC8A0680A);
    REQUIRE(pid_request(ctx1, 5, 10) == 0);
    REQUIRE(pid_request(ctx2, 1, 20, 3) == 0);
    CHECK(query(3) == 3);
    CHECK(query(0x0D, 0) == 1);
    CHECK(query(0x0D, 3) == 3);
    CHECK(total_count(1) == 2);
    CHECK(pid_request(ctx1, 2, 10) == 0xC8A06810);
    REQUIRE(pid_request(ctx2, 2, 20) == 0);
    CHECK(query(3) == 0);
    CHECK(query(0x0D, 3) == 1);

    REQUIRE(pid_request(ctx1, 1, 10, 2) == 0);
    CHECK(pid_request(ctx2, 1, 20, 1) == 0xC8A0680E);
    CHECK(query(3) == 2);
    CHECK(query(0x0F) == 0);
    CHECK(ctx1.CommandBuffer()[3] == 1);
    REQUIRE(pid_request(ctx1, 2, 10) == 0);
    CHECK(query(0x0F) == 0);
    CHECK(ctx1.CommandBuffer()[3] == 0);
    REQUIRE(pid_request(ctx1, 1, 10, 0x101) == 0);
    CHECK(query(3) == 1);
    REQUIRE(pid_request(ctx1, 1, 10, 0x100) == 0);
    CHECK(query(3) == 0);

    REQUIRE(pid_request(ctx2, 1, 20, 1) == 0);
    REQUIRE(pid_request(ctx2, 4, 20) == 0);
    client2.reset();
    CHECK(query(3) == 0);
    CHECK(query(0x0D, 0) == 1);
    REQUIRE(pid_request(ctx1, 4, 10) == 0);
    REQUIRE(pid_request(ctx1, 5, 10) == 0);
    client1.reset();
}
