// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <array>
#include <memory>
#include <catch2/catch_test_macros.hpp>
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/ipc.h"
#include "core/hle/kernel/handle_table.h"
#include "core/hle/kernel/hle_ipc.h"
#include "core/hle/kernel/process.h"
#include "core/hle/kernel/semaphore.h"
#include "core/hle/kernel/thread.h"
#include "core/hle/service/sm/srv.h"

TEST_CASE("SRV notification subscriptions and delivery", "[core][srv]") {
    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    auto process1 = kernel.CreateProcess(kernel.CreateCodeSet("first", 1));
    auto process2 = kernel.CreateProcess(kernel.CreateCodeSet("second", 2));
    auto thread1 = std::make_shared<Kernel::Thread>(kernel, 0);
    auto thread2 = std::make_shared<Kernel::Thread>(kernel, 0);
    thread1->owner_process = process1;
    thread2->owner_process = process2;
    auto [server1, client1] = kernel.CreateSessionPair();
    auto [server2, client2] = kernel.CreateSessionPair();
    Kernel::HLERequestContext ctx1(kernel, server1, thread1);
    Kernel::HLERequestContext ctx2(kernel, server2, thread2);
    Service::SM::SRV service(system);

    const auto request = [&](Kernel::HLERequestContext& ctx, u16 command, u32 count, u32 arg1 = 0,
                             u32 arg2 = 0) {
        ctx.CommandBuffer()[0] = IPC::MakeHeader(command, count, 0);
        ctx.CommandBuffer()[1] = arg1;
        ctx.CommandBuffer()[2] = arg2;
        service.HandleSyncRequest(ctx);
        return ctx.CommandBuffer()[1];
    };
    const auto enable = [&](Kernel::HLERequestContext& ctx, Kernel::Process& process) {
        REQUIRE(request(ctx, 2, 0) == 0);
        std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH> output{};
        REQUIRE(ctx.WriteToOutgoingCommandBuffer(output.data(), process) == ResultSuccess);
        auto semaphore = std::dynamic_pointer_cast<Kernel::Semaphore>(
            process.handle_table.GetGeneric(output[3]));
        REQUIRE(semaphore != nullptr);
        return semaphore;
    };

    CHECK(request(ctx1, 9, 1, 0x304) == 0xD8806404);
    auto semaphore1 = enable(ctx1, *process1);
    auto semaphore2 = enable(ctx2, *process2);
    CHECK(enable(ctx1, *process1) == semaphore1);
    REQUIRE(request(ctx1, 9, 1, 0x304) == 0);
    CHECK(request(ctx1, 9, 1, 0x304) == 0xD9006403);
    REQUIRE(request(ctx2, 9, 1, 0x304) == 0);
    REQUIRE(request(ctx1, 0xC, 2, 0x304, 0) == 0);
    CHECK(semaphore1->available_count == 1);
    CHECK(semaphore2->available_count == 1);
    semaphore1->Acquire(nullptr);
    semaphore2->Acquire(nullptr);
    REQUIRE(request(ctx1, 0xB, 0) == 0);
    CHECK(ctx1.CommandBuffer()[2] == 0x304);
    REQUIRE(request(ctx2, 0xB, 0) == 0);
    CHECK(ctx2.CommandBuffer()[2] == 0x304);
    CHECK(request(ctx1, 0xB, 0) == 0xD8806404);

    REQUIRE(request(ctx2, 0xA, 1, 0x304) == 0);
    CHECK(request(ctx2, 0xA, 1, 0x304) == 0xD8806404);
    for (int i = 0; i < 16; ++i) {
        REQUIRE(request(ctx1, 0xC, 2, 0x304, 0) == 0);
    }
    CHECK(request(ctx1, 0xC, 2, 0x304, 1) == 0);
    CHECK(semaphore1->available_count == 16);
    CHECK(semaphore2->available_count == 0);
    CHECK(request(ctx1, 0xC, 2, 0x304, 0) == 0xD8606408);
    CHECK(request(ctx1, 0xC, 2, 0x304, 2) == 0);
    for (int i = 0; i < 16; ++i) {
        semaphore1->Acquire(nullptr);
        REQUIRE(request(ctx1, 0xB, 0) == 0);
        CHECK(ctx1.CommandBuffer()[2] == 0x304);
    }
    CHECK(request(ctx1, 0xB, 0) == 0xD8806404);

    for (u32 id = 1; id <= 16; ++id) {
        REQUIRE(request(ctx1, 9, 1, id) == 0);
    }
    CHECK(request(ctx1, 9, 1, 17) == 0xD9006405);
    REQUIRE(request(ctx1, 0xC, 2, 1, 0) == 0);
    REQUIRE(request(ctx1, 0xC, 2, 2, 0) == 0);
    semaphore1->Acquire(nullptr);
    REQUIRE(request(ctx1, 0xB, 0) == 0);
    CHECK(ctx1.CommandBuffer()[2] == 1);
    semaphore1->Acquire(nullptr);
    REQUIRE(request(ctx1, 0xB, 0) == 0);
    CHECK(ctx1.CommandBuffer()[2] == 2);
}
