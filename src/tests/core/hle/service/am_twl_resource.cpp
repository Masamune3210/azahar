// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <array>
#include <memory>
#include <catch2/catch_test_macros.hpp>
#include "core/core.h"
#include "core/core_timing.h"
#include "core/file_sys/archive_nand.h"
#include "core/hle/ipc.h"
#include "core/hle/kernel/hle_ipc.h"
#include "core/hle/kernel/kernel.h"
#include "core/hle/kernel/process.h"
#include "core/hle/service/am/am_net.h"
#include "core/hle/service/am/am_sys.h"
#include "core/hle/service/am/am_u.h"

TEST_CASE("AM TWL resource response contains four capacity values", "[core][am]") {
    Core::Timing timing(1, 100);
    Core::System system;
    Memory::MemorySystem memory{system};
    Kernel::KernelSystem kernel(memory, timing, [] {}, Kernel::MemoryMode::NewProd, 1);
    auto process = kernel.CreateProcess(kernel.CreateCodeSet("", 0));
    const std::array<std::shared_ptr<Service::AM::Module::Interface>, 3> services{
        std::make_shared<Service::AM::AM_U>(nullptr),
        std::make_shared<Service::AM::AM_SYS>(nullptr),
        std::make_shared<Service::AM::AM_NET>(nullptr),
    };
    for (const auto& service : services) {
        auto [server, client] = kernel.CreateSessionPair();
        Kernel::HLERequestContext ctx(kernel, std::move(server), nullptr);
        const u32_le request[]{IPC::MakeHeader(0x20, 0, 0)};
        REQUIRE(ctx.PopulateFromIncomingCommandBuffer(request, process) == ResultSuccess);
        service->HandleSyncRequest(ctx);

        std::array<u32_le, IPC::COMMAND_BUFFER_LENGTH> response{};
        REQUIRE(ctx.WriteToOutgoingCommandBuffer(response.data(), *process) == ResultSuccess);
        REQUIRE(response[0] == IPC::MakeHeader(0x20, 9, 0));
        REQUIRE(response[1] == ResultSuccess.raw);
        for (std::size_t i = 0; i < 4; ++i) {
            const u64 value = static_cast<u64>(response[2 + i * 2]) |
                              (static_cast<u64>(response[3 + i * 2]) << 32);
            CHECK(value == FileSys::STUBBED_NAND_FREE_BYTES);
        }
        CHECK(FileSys::STUBBED_NAND_FREE_BYTES / 16384 == 65536);
    }
}
