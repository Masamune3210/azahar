// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <array>
#include <memory>
#include <catch2/catch_test_macros.hpp>
#include "core/core.h"
#include "core/core_timing.h"
#include "core/hle/ipc.h"
#include "core/hle/kernel/hle_ipc.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/process.h"
#include "core/hle/service/am/am_net.h"
#include "core/hle/service/am/am_sys.h"
#include "core/hle/service/am/am_u.h"

TEST_CASE("AM ticket limit stub returns empty records", "[core][am]") {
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
        for (const u32 count : {0U, 1U, 2U}) {
            std::fill(buffer.GetPtr(), buffer.GetPtr() + buffer.GetSize(), 0xab);
            auto [server, client] = kernel.CreateSessionPair();
            Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
            const u32_le request[]{IPC::MakeHeader(0x26, 1, 4),       count,
                                   IPC::MappedBufferDesc(16, IPC::R), address,
                                   IPC::MappedBufferDesc(48, IPC::W), address + 32};
            REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, process) == ResultSuccess);
            service->HandleSyncRequest(ctx);

            std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH> response{};
            REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *process) == ResultSuccess);
            CHECK(response[0] == IPC::MakeHeader(0x26, 1, 4));
            CHECK(response[1] == ResultSuccess.raw);
            CHECK(response[2] == request[2]);
            CHECK(response[3] == address);
            CHECK(response[4] == request[4]);
            CHECK(response[5] == address + 32);
            CHECK(std::all_of(buffer.GetPtr() + 32, buffer.GetPtr() + 32 + count * 16,
                              [](u8 value) { return value == 0; }));
            CHECK(buffer.GetPtr()[32 + count * 16] == 0xab);
        }

        auto [server, client] = kernel.CreateSessionPair();
        Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
        const u32_le request[]{IPC::MakeHeader(0x26, 1, 4),       2,
                               IPC::MappedBufferDesc(8, IPC::R),  address,
                               IPC::MappedBufferDesc(32, IPC::W), address + 32};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);
        CHECK(ctx.CommandBuffer()[0] == IPC::MakeHeader(0x26, 1, 0));
        CHECK(ctx.CommandBuffer()[1] == IPC::ResultInvalidBufferDescriptor.raw);
    }

    REQUIRE(process->vm_manager.UnmapRange(address, static_cast<u32>(buffer.GetSize())) ==
            ResultSuccess);
}
