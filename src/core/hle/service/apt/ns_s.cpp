// Copyright 2015-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include "common/archives.h"
#include "common/logging/log.h"
#include "core/hle/ipc_helpers.h"
#include "core/hle/kernel/process.h"
#include "core/hle/service/apt/ns_s.h"

namespace Service::NS {

NS_S::NS_S(std::shared_ptr<Service::APT::Module> apt)
    : Service::APT::Module::NSInterface(std::move(apt), "ns:s", 3) {
    static const FunctionInfo functions[] = {
        // clang-format off
        {0x0001, nullptr, "LaunchFIRM"},
        {0x0002, nullptr, "LaunchTitle"},
        {0x0003, nullptr, "TerminateApplication"},
        {0x0004, nullptr, "TerminateProcess"},
        {0x0005, nullptr, "LaunchApplicationFIRM"},
        {0x0006, &NS_S::SetWirelessRebootInfo, "SetWirelessRebootInfo"},
        {0x0007, &NS_S::CardUpdateInitialize, "CardUpdateInitialize"},
        {0x0008, nullptr, "CardUpdateShutdown"},
        {0x000D, nullptr, "SetTWLBannerHMAC"},
        {0x000E, &NS_S::ShutdownAsync, "ShutdownAsync"},
        {0x0010, &NS_S::RebootSystem, "RebootSystem"},
        {0x0011, nullptr, "TerminateTitle"},
        {0x0012, nullptr, "SetApplicationCpuTimeLimit"},
        {0x0015, nullptr, "LaunchApplication"},
        {0x0016, &NS_S::RebootSystemClean, "RebootSystemClean"},
        // clang-format on
    };
    RegisterHandlers(functions);
}

void NS_S::HandleSyncRequest(Kernel::HLERequestContext& ctx) {
    if (ctx.GetTranslationError().empty() &&
        ctx.CommandBuffer()[0] == IPC::MakeHeader(0x0002, 3, 0) && ctx.CommandBuffer()[3] == 0) {
        const u64 title_id = static_cast<u64>(ctx.CommandBuffer()[1]) |
                             (static_cast<u64>(ctx.CommandBuffer()[2]) << 32);
        for (const auto& process : ctx.Kernel().GetProcessList()) {
            if (title_id != 0 && process->status == Kernel::ProcessStatus::Running &&
                process->codeset && process->codeset->program_id == title_id) {
                LOG_DEBUG(Service_NS, "Title {:#018x} is already running with PID {}", title_id,
                          process->process_id);
                IPC::RequestBuilder rb(ctx, 0x0002, 2, 0);
                rb.Push(ResultSuccess);
                rb.Push(process->process_id);
                return;
            }
        }
    }

    // Preserve the existing unimplemented-command behavior until PM can launch missing titles.
    Service::APT::Module::NSInterface::HandleSyncRequest(ctx);
}

} // namespace Service::NS

SERIALIZE_EXPORT_IMPL(Service::NS::NS_S)
