// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <catch2/catch_test_macros.hpp>
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/ipc.h"
#include "core/hle/kernel/hle_ipc.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/shared_page.h"
#include "core/hle/service/gsp/gsp_lcd.h"

TEST_CASE("GSP LCD sets the shared 3D LED state", "[core][gsp]") {
    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    auto [server, client] = kernel.CreateSessionPair();
    Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
    Service::GSP::GSP_LCD service;

    for (const u32 state : {1U, 0U, 0x1234ab02U}) {
        ctx.CommandBuffer()[0] = IPC::MakeHeader(0x13, 1, 0);
        ctx.CommandBuffer()[1] = state;
        service.HandleSyncRequest(ctx);
        CHECK(ctx.CommandBuffer()[0] == IPC::MakeHeader(0x13, 1, 0));
        CHECK(ctx.CommandBuffer()[1] == 0);
        CHECK(kernel.GetSharedPageHandler().GetSharedPage().ledstate_3d == static_cast<u8>(state));
    }
}
