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
#include "core/hle/service/ac/ac_i.h"
#include "core/hle/service/ac/ac_u.h"

TEST_CASE("AC SetFromApplication config update", "[core][ac]") {
    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    auto process = kernel.CreateProcess(kernel.CreateCodeSet("", 0));
    auto mem = std::make_shared<BufferMem>(Memory::CITRA_PAGE_SIZE);
    MemoryRef buffer{mem};
    constexpr VAddr address = 0x10000000;
    constexpr u32 config_size = 0x200;
    REQUIRE(process->vm_manager
                .MapBackingMemory(address, buffer, static_cast<u32>(buffer.GetSize()),
                                  Kernel::MemoryState::Private)
                .Code() == ResultSuccess);
    for (u32 i = 0; i < config_size; ++i) {
        buffer.GetPtr()[i] = static_cast<u8>(i ^ (i >> 8));
    }
    const std::array<std::shared_ptr<Service::AC::Module::Interface>, 2> services{
        std::make_shared<Service::AC::AC_U>(nullptr),
        std::make_shared<Service::AC::AC_I>(nullptr),
    };
    for (const auto& service : services) {
        for (const u32 value : {0U, 1U, 2U, 3U, 4U, 5U, 6U, 7U, 255U, 256U, 260U}) {
            std::fill(buffer.GetPtr() + config_size, buffer.GetPtr() + 2 * config_size + 1, 0xab);
            auto [server, client] = kernel.CreateSessionPair();
            Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
            const u32_le request[]{IPC::MakeHeader(0x2c, 1, 2), value,
                                   IPC::StaticBufferDesc(config_size, 0), address};
            REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, process) == ResultSuccess);
            service->HandleSyncRequest(ctx);

            std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH + 2> response{};
            response[IPC::COMMAND_BUFFER_LENGTH] = IPC::StaticBufferDesc(config_size, 0);
            response[IPC::COMMAND_BUFFER_LENGTH + 1] = address + config_size;
            REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *process) == ResultSuccess);
            const u8 application_type = static_cast<u8>(value);
            CHECK(response[0] == IPC::MakeHeader(0x2c, 1, 2));
            CHECK(response[1] == (application_type < 7 ? ResultSuccess.raw : 0xE0409FFF));
            CHECK(response[2] == IPC::StaticBufferDesc(config_size, 0));
            CHECK(response[3] == address + config_size);
            if (application_type < 7) {
                CHECK(std::equal(buffer.GetPtr(), buffer.GetPtr() + 7,
                                 buffer.GetPtr() + config_size));
                CHECK(buffer.GetPtr()[config_size + 7] == application_type);
                CHECK(std::equal(buffer.GetPtr() + 8, buffer.GetPtr() + config_size,
                                 buffer.GetPtr() + config_size + 8));
            }
            CHECK(buffer.GetPtr()[2 * config_size] == 0xab);
        }
        auto [server, client] = kernel.CreateSessionPair();
        Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
        const u32_le request[]{IPC::MakeHeader(0x2c, 1, 2), 4,
                               IPC::StaticBufferDesc(config_size - 1, 0), address};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);
        CHECK(ctx.CommandBuffer()[0] == IPC::MakeHeader(0x2c, 1, 0));
        CHECK(ctx.CommandBuffer()[1] == IPC::ResultInvalidBufferDescriptor.raw);
    }
    REQUIRE(process->vm_manager.UnmapRange(address, static_cast<u32>(buffer.GetSize())) ==
            ResultSuccess);
}
