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

TEST_CASE("NDM default daemon overrides belong to a session", "[core][ndm]") {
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

    const auto request = [&](Kernel::HLERequestContext& ctx, u16 command, u32 count, u32 arg = 0) {
        ctx.CommandBuffer()[0] = IPC::MakeHeader(command, count, 0);
        ctx.CommandBuffer()[1] = arg;
        service->HandleSyncRequest(ctx);
        return ctx.CommandBuffer()[1];
    };
    const auto default_mask = [&](Kernel::HLERequestContext& ctx) {
        REQUIRE(request(ctx, 0x16, 0) == 0);
        return ctx.CommandBuffer()[2];
    };
    const auto status = [&](Kernel::HLERequestContext& ctx, u32 daemon) {
        REQUIRE(request(ctx, 0x0D, 1, daemon) == 0);
        return ctx.CommandBuffer()[2];
    };

    CHECK(default_mask(ctx1) == 9);
    CHECK(request(ctx1, 0x15, 0) == 0xC8A0680E);
    REQUIRE(request(ctx1, 0x14, 1, 0x10F) == 0);
    CHECK(default_mask(ctx2) == 0x0F);
    CHECK(request(ctx2, 0x14, 1, 0) == 0xC8A06809);
    CHECK(request(ctx2, 0x15, 0) == 0xC8A0680E);
    REQUIRE(request(ctx1, 0x06, 1, 1) == 0);
    REQUIRE(request(ctx1, 0x14, 1, 0x0E) == 0);
    REQUIRE(request(ctx1, 0x14, 1, 0xFF) == 0);
    CHECK(default_mask(ctx2) == 0xFF);
    CHECK(status(ctx1, 0) == 3);
    REQUIRE(request(ctx1, 0x15, 0) == 0);
    CHECK(default_mask(ctx2) == 9);
    CHECK(status(ctx1, 0) == 3);
    REQUIRE(request(ctx1, 0x07, 1, 1) == 0);
    CHECK(status(ctx1, 0) == 1);
    CHECK(request(ctx1, 0x07, 1, 1) == 0xC8A0680D);
    CHECK(status(ctx1, 0) == 1);

    REQUIRE(request(ctx2, 0x14, 1, 0) == 0);
    CHECK(status(ctx1, 0) == 3);
    client2.reset();
    CHECK(default_mask(ctx1) == 9);
    CHECK(status(ctx1, 0) == 1);
    REQUIRE(request(ctx1, 0x14, 1, 0x0F) == 0);
    client1.reset();
}

TEST_CASE("NDM daemon suspensions belong to sessions", "[core][ndm]") {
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

    const auto request = [&](Kernel::HLERequestContext& ctx, u16 command, u32 arg) {
        ctx.CommandBuffer()[0] = IPC::MakeHeader(command, 1, 0);
        ctx.CommandBuffer()[1] = arg;
        service->HandleSyncRequest(ctx);
        return ctx.CommandBuffer()[1];
    };
    const auto counts = [&](Kernel::HLERequestContext& ctx, u32 daemon, u32 own, u32 total) {
        REQUIRE(request(ctx, 0x0E, daemon) == 0);
        CHECK(ctx.CommandBuffer()[2] == own);
        CHECK(ctx.CommandBuffer()[3] == total);
    };
    const auto status = [&](Kernel::HLERequestContext& ctx, u32 daemon, u32 expected) {
        REQUIRE(request(ctx, 0x0D, daemon) == 0);
        CHECK(ctx.CommandBuffer()[2] == expected);
    };

    counts(ctx1, 0, 0, 0);
    counts(ctx1, 1, 0, 1);
    status(ctx1, 1, 3);
    CHECK(request(ctx1, 0x06, 0) == 0xD8E06BED);
    CHECK(request(ctx1, 0x06, 0x10) == 0xD8E06BED);
    CHECK(request(ctx1, 0x07, 0x11) == 0xD8E06BED);
    CHECK(request(ctx1, 0x0D, 4) == 0xD8E06BED);
    CHECK(request(ctx1, 0x0E, 4) == 0xD8E06BED);

    REQUIRE(request(ctx1, 0x06, 1) == 0);
    CHECK(request(ctx2, 0x07, 1) == 0xC8A0680D);
    counts(ctx1, 0, 1, 1);
    REQUIRE(request(ctx1, 0x06, 1) == 0);
    REQUIRE(request(ctx2, 0x06, 1) == 0);
    counts(ctx1, 0, 2, 2);
    counts(ctx2, 0, 1, 2);
    CHECK(request(ctx2, 0x07, 3) == 0xC8A0680D);
    counts(ctx2, 0, 1, 2);
    REQUIRE(request(ctx1, 0x07, 1) == 0);
    counts(ctx1, 0, 1, 2);
    client2.reset();
    counts(ctx1, 0, 1, 1);
    status(ctx1, 0, 3);
    REQUIRE(request(ctx1, 0x07, 1) == 0);
    status(ctx1, 0, 1);
    CHECK(request(ctx1, 0x07, 1) == 0xC8A0680D);

    REQUIRE(request(ctx1, 0x06, 1) == 0);
    REQUIRE(request(ctx1, 0x14, 8) == 0);
    counts(ctx1, 0, 1, 2);
    REQUIRE(request(ctx1, 0x07, 1) == 0);
    counts(ctx1, 0, 0, 1);
    status(ctx1, 0, 3);
    ctx1.CommandBuffer()[0] = IPC::MakeHeader(0x15, 0, 0);
    service->HandleSyncRequest(ctx1);
    REQUIRE(ctx1.CommandBuffer()[1] == 0);
    counts(ctx1, 0, 0, 0);
    status(ctx1, 0, 1);

    for (u32 i = 0; i < 100; ++i) {
        REQUIRE(request(ctx1, 0x06, 1) == 0);
    }
    CHECK(request(ctx1, 0x06, 3) == 0xC8A0680E);
    counts(ctx1, 0, 100, 1);
    counts(ctx1, 1, 0, 1);
    client1.reset();
}
