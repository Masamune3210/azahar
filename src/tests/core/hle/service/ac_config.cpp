// Copyright 2027 Azahar Emulator Project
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
#include "core/hle/service/ac/ac_i.h"
#include "core/hle/service/ac/ac_u.h"

TEST_CASE("AC default config, priority and EULA version", "[core][ac]") {
    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    auto process = kernel.CreateProcess(kernel.CreateCodeSet("", 0));
    auto mem = std::make_shared<BufferMem>(Memory::CITRA_PAGE_SIZE);
    MemoryRef buffer{mem};
    constexpr VAddr address = 0x10000000;
    constexpr u32 size = 0x200;
    REQUIRE(process->vm_manager
                .MapBackingMemory(address, buffer, static_cast<u32>(buffer.GetSize()),
                                  Kernel::MemoryState::Private)
                .Code() == ResultSuccess);
    const std::array<std::shared_ptr<Service::AC::Module::Interface>, 2> services{
        std::make_shared<Service::AC::AC_U>(nullptr),
        std::make_shared<Service::AC::AC_I>(nullptr),
    };
    for (const auto& service : services) {
        auto [server, client] = kernel.CreateSessionPair();
        Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
        std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH + 2> response{};
        response[IPC::COMMAND_BUFFER_LENGTH] = IPC::StaticBufferDesc(size, 0);
        response[IPC::COMMAND_BUFFER_LENGTH + 1] = address;
        const u32_le default_request[]{IPC::MakeHeader(1, 0, 0)};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(default_request, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);
        REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *process) == ResultSuccess);
        CHECK(response[1] == ResultSuccess.raw);
        for (u32 i = 0; i < size; ++i) {
            const u8 expected = i == 0 ? 0xBF : i >= 8 && i < 14 ? 0xFF : 0;
            CHECK(buffer.GetPtr()[i] == expected);
        }

        buffer.GetPtr()[6] = 2;
        const u32_le priority_request[]{IPC::MakeHeader(0x27, 0, 2), IPC::StaticBufferDesc(size, 1),
                                        address};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(priority_request, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);
        CHECK(ctx.CommandBuffer()[1] == ResultSuccess.raw);
        CHECK(ctx.CommandBuffer()[2] == 2);

        const u32_le eula_request[]{IPC::MakeHeader(0x2d, 2, 2), 0x123, 0x145,
                                    IPC::StaticBufferDesc(size, 0), address};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(eula_request, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);
        response[IPC::COMMAND_BUFFER_LENGTH + 1] = address + size;
        REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *process) == ResultSuccess);
        CHECK(response[1] == ResultSuccess.raw);
        for (u32 i = 0; i < size; ++i) {
            const u8 expected = i == 0x1A ? 0x45 : i == 0x1B ? 0x23 : buffer.GetPtr()[i];
            CHECK(buffer.GetPtr()[size + i] == expected);
        }

        const u32_le invalid_priority[]{IPC::MakeHeader(0x27, 0, 2),
                                        IPC::StaticBufferDesc(size - 1, 1), address};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(invalid_priority, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);
        CHECK(ctx.CommandBuffer()[1] == IPC::ResultInvalidBufferDescriptor.raw);
        const u32_le invalid_eula[]{IPC::MakeHeader(0x2d, 2, 2), 1, 2,
                                    IPC::StaticBufferDesc(size - 1, 0), address};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(invalid_eula, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);
        CHECK(ctx.CommandBuffer()[1] == IPC::ResultInvalidBufferDescriptor.raw);
    }
    REQUIRE(process->vm_manager.UnmapRange(address, static_cast<u32>(buffer.GetSize())) ==
            ResultSuccess);
}
