// Copyright 2014-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include "common/archives.h"
#include "core/core.h"
#include "core/hle/ipc_helpers.h"
#include "core/hle/service/ndm/ndm_u.h"

SERIALIZE_EXPORT_IMPL(Service::NDM::NDM_U)

namespace Service::NDM {

u8 NDM_U::ExclusiveDaemonMask(ExclusiveState state) {
    switch (state) {
    case ExclusiveState::Infrastructure:
        return 0x1;
    case ExclusiveState::LocalCommunications:
        return 0xF;
    case ExclusiveState::Streetpass:
    case ExclusiveState::StreetpassData:
        return 0xE;
    case ExclusiveState::None:
        return 0;
    }
    LOG_ERROR(Service_NDM, "Invalid stored exclusive state 0x{:08X}", state);
    return 0;
}

Result NDM_U::SetExclusiveState(u32 pid, ExclusiveState state) {
    if (state != ExclusiveState::None && exclusive_owner_pid != 0 && exclusive_owner_pid == pid) {
        LOG_WARNING(Service_NDM, "Process {} already owns exclusive mode", pid);
        return Result{0xC8A06811};
    }
    if (state == ExclusiveState::None && exclusive_owner_pid != 0 && exclusive_owner_pid != pid) {
        LOG_WARNING(Service_NDM, "Process {} does not own exclusive mode", pid);
        return Result{0xC8A06810};
    }
    if (state_lock_count != 0 && state_lock_pid != pid) {
        LOG_WARNING(Service_NDM, "State is locked by another process");
        return Result{0xC8A0680A};
    }
    if (exclusive_state == ExclusiveState::LocalCommunications && state != ExclusiveState::None) {
        LOG_WARNING(Service_NDM, "Cannot change directly from local communications mode");
        return Result{0xC8A0680E};
    }

    const u8 changed = ExclusiveDaemonMask(exclusive_state) ^ ExclusiveDaemonMask(state);
    exclusive_state = state;
    exclusive_owner_pid = state == ExclusiveState::None ? 0 : pid;
    for (std::size_t index = 0; index < daemon_status.size(); ++index) {
        if (changed & (1u << index)) {
            UpdateDaemonStatus(index);
        }
    }
    LOG_WARNING(Service_NDM, "(STUBBED) exclusive-mode network and daemon scheduling");
    return ResultSuccess;
}

void NDM_U::EnterExclusiveState(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const u32 raw_state = rp.Pop<u32>();
    const u32 pid = rp.PopPID();
    session_pids[ctx.Session()] = pid;
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    if (raw_state == 0) {
        LOG_WARNING(Service_NDM, "Invalid exclusive state 0");
        rb.Push(Result{0xD8E06BED});
        return;
    }
    const u8 state = static_cast<u8>(raw_state);
    if (state > static_cast<u8>(ExclusiveState::StreetpassData)) {
        LOG_WARNING(Service_NDM, "Unsupported exclusive state 0x{:08X}", raw_state);
        rb.Push(Result{0xD8E06BED});
        return;
    }
    rb.Push(SetExclusiveState(pid, static_cast<ExclusiveState>(state)));
}

void NDM_U::LeaveExclusiveState(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const u32 pid = rp.PopPID();
    session_pids[ctx.Session()] = pid;
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(SetExclusiveState(pid, ExclusiveState::None));
}

void NDM_U::QueryExclusiveMode(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.PushEnum(exclusive_state);
}

void NDM_U::LockState(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const u32 pid = rp.PopPID();
    session_pids[ctx.Session()] = pid;
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    if (state_lock_count != 0 && state_lock_pid != pid) {
        LOG_WARNING(Service_NDM, "State is locked by another process");
        rb.Push(Result{0xC8A0680A});
        return;
    }
    state_lock_pid = pid;
    ++state_lock_count;
    daemon_lock_enabled = true;
    rb.Push(ResultSuccess);
}

void NDM_U::UnlockState(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const u32 pid = rp.PopPID();
    session_pids[ctx.Session()] = pid;
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    if (state_lock_count == 0) {
        LOG_WARNING(Service_NDM, "State is not locked");
        rb.Push(Result{0xC8A0680B});
        return;
    }
    if (state_lock_pid != pid) {
        LOG_WARNING(Service_NDM, "State is locked by another process");
        rb.Push(Result{0xC8A0680A});
        return;
    }
    if (--state_lock_count == 0) {
        state_lock_pid = 0;
        daemon_lock_enabled = false;
    }
    rb.Push(ResultSuccess);
}

void NDM_U::SuspendDaemons(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const u32 bit_mask = rp.Pop<u32>();
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    if (bit_mask == 0 || (bit_mask & ~0xFu) != 0) {
        LOG_WARNING(Service_NDM, "Invalid daemon mask 0x{:08X}", bit_mask);
        rb.Push(Result{0xD8E06BED});
        return;
    }

    auto& counts = session_suspensions[ctx.Session()];
    for (std::size_t index = 0; index < counts.size(); ++index) {
        if ((bit_mask & (1u << index)) && counts[index] >= 100) {
            LOG_WARNING(Service_NDM, "Daemon {} suspension limit reached", index);
            rb.Push(Result{0xC8A0680E});
            return;
        }
    }
    for (std::size_t index = 0; index < counts.size(); ++index) {
        if ((bit_mask & (1u << index)) && counts[index]++ == 0) {
            ++daemon_suspend_counter[index];
            UpdateDaemonStatus(index);
        }
    }
    rb.Push(ResultSuccess);
    LOG_WARNING(Service_NDM, "(STUBBED) daemon scheduling, bit_mask=0x{:08X}", bit_mask);
}

void NDM_U::ResumeDaemons(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const u32 bit_mask = rp.Pop<u32>();
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    if (bit_mask == 0 || (bit_mask & ~0xFu) != 0) {
        LOG_WARNING(Service_NDM, "Invalid daemon mask 0x{:08X}", bit_mask);
        rb.Push(Result{0xD8E06BED});
        return;
    }

    const auto session = session_suspensions.find(ctx.Session());
    for (std::size_t index = 0; index < daemon_status.size(); ++index) {
        if ((bit_mask & (1u << index)) &&
            (session == session_suspensions.end() || session->second[index] == 0)) {
            LOG_WARNING(Service_NDM, "Daemon {} is not suspended by this session", index);
            rb.Push(Result{0xC8A0680D});
            return;
        }
    }
    auto& counts = session->second;
    for (std::size_t index = 0; index < counts.size(); ++index) {
        if ((bit_mask & (1u << index)) && --counts[index] == 0) {
            --daemon_suspend_counter[index];
            UpdateDaemonStatus(index);
        }
    }
    if (std::all_of(counts.begin(), counts.end(), [](u32 count) { return count == 0; })) {
        session_suspensions.erase(session);
    }
    rb.Push(ResultSuccess);
    LOG_WARNING(Service_NDM, "(STUBBED) daemon scheduling, bit_mask=0x{:08X}", bit_mask);
}

void NDM_U::SuspendScheduler(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    bool perform_in_background = rp.Pop<bool>();

    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(ResultSuccess);
    LOG_WARNING(Service_NDM, "(STUBBED) perform_in_background={}", perform_in_background);
}

void NDM_U::ResumeScheduler(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(ResultSuccess);
    LOG_WARNING(Service_NDM, "(STUBBED)");
}

void NDM_U::QueryStatus(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    u8 daemon = rp.Pop<u8>();

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    if (daemon >= daemon_status.size()) {
        LOG_WARNING(Service_NDM, "Invalid daemon index {}", daemon);
        rb.Push(Result{0xD8E06BED});
        rb.Push<u32>(0);
        return;
    }
    rb.Push(ResultSuccess);
    rb.PushEnum(daemon_status[daemon]);
    LOG_WARNING(Service_NDM, "(STUBBED) daemon scheduling, daemon=0x{:02X}", daemon);
}

void NDM_U::GetDaemonDisableCount(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const u8 daemon = rp.Pop<u8>();
    IPC::RequestBuilder rb = rp.MakeBuilder(3, 0);
    if (daemon >= daemon_status.size()) {
        LOG_WARNING(Service_NDM, "Invalid daemon index {}", daemon);
        rb.Push(Result{0xD8E06BED});
        rb.Push<u32>(0);
        rb.Push<u32>(0);
        return;
    }
    const auto session = session_suspensions.find(ctx.Session());
    const u32 session_count = session == session_suspensions.end() ? 0 : session->second[daemon];
    const u32 default_disabled = (static_cast<u32>(default_daemon_bit_mask) & (1u << daemon)) == 0;
    const u32 exclusive_disabled = (ExclusiveDaemonMask(exclusive_state) & (1u << daemon)) != 0;
    const u32 total = daemon_suspend_counter[daemon] + default_disabled + exclusive_disabled;
    rb.Push(ResultSuccess);
    rb.Push(session_count);
    rb.Push(total);
    LOG_WARNING(Service_NDM, "(STUBBED) daemon scheduling, daemon=0x{:02X}, session={}, total={}",
                daemon, session_count, total);
}

void NDM_U::GetSchedulerDisableCount(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);

    IPC::RequestBuilder rb = rp.MakeBuilder(3, 0);
    rb.Push(ResultSuccess);
    rb.Push<u32>(0); // current session disable count
    rb.Push<u32>(exclusive_state == ExclusiveState::LocalCommunications ? 1 : 0);
    LOG_WARNING(Service_NDM, "(STUBBED) scheduler suspension accounting");
}

void NDM_U::SetScanInterval(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    scan_interval = rp.Pop<u32>();

    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(ResultSuccess);
    LOG_WARNING(Service_NDM, "(STUBBED) scan_interval=0x{:08X}", scan_interval);
}

void NDM_U::GetScanInterval(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push(scan_interval);
    LOG_WARNING(Service_NDM, "(STUBBED)");
}

void NDM_U::SetRetryInterval(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    retry_interval = rp.Pop<u32>();

    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(ResultSuccess);
    LOG_WARNING(Service_NDM, "(STUBBED) retry_interval=0x{:08X}", retry_interval);
}

void NDM_U::GetRetryInterval(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push(retry_interval);
    LOG_WARNING(Service_NDM, "(STUBBED)");
}

void NDM_U::UpdateDaemonStatus(std::size_t index) {
    const u32 bit = 1u << index;
    const bool enabled = (static_cast<u32>(default_daemon_bit_mask) & bit) != 0 &&
                         daemon_suspend_counter[index] == 0 &&
                         (ExclusiveDaemonMask(exclusive_state) & bit) == 0;
    daemon_status[index] = enabled ? DaemonStatus::Idle : DaemonStatus::Suspended;
    const u32 mask = static_cast<u32>(daemon_bit_mask);
    daemon_bit_mask = static_cast<DaemonMask>(enabled ? mask | bit : mask & ~bit);
}

void NDM_U::MigrateLegacyDaemonSuspensions() {
    if (std::any_of(daemon_suspend_counter.begin(), daemon_suspend_counter.end(),
                    [](u32 count) { return count != 0; })) {
        if (connected_sessions.size() == 1) {
            session_suspensions[connected_sessions.front().session] = daemon_suspend_counter;
            for (auto& count : daemon_suspend_counter) {
                count = count != 0 ? 1 : 0;
            }
        } else {
            LOG_WARNING(Service_NDM,
                        "Cannot recover daemon suspension owners from an older save state");
            daemon_suspend_counter.fill(0);
        }
    }
    for (std::size_t index = 0; index < daemon_status.size(); ++index) {
        UpdateDaemonStatus(index);
    }
}

void NDM_U::SetDefaultDaemonMask(u8 bit_mask) {
    const u32 changed = static_cast<u32>(default_daemon_bit_mask) ^ bit_mask;
    default_daemon_bit_mask = static_cast<DaemonMask>(bit_mask);
    for (std::size_t index = 0; index < daemon_status.size(); ++index) {
        if (changed & (1u << index)) {
            UpdateDaemonStatus(index);
        }
    }
}

bool NDM_U::RestoreDefaultDaemons(const std::shared_ptr<Kernel::ServerSession>& session) {
    if (!default_daemon_override_owner || default_daemon_override_owner != session) {
        return false;
    }
    default_daemon_override_owner.reset();
    SetDefaultDaemonMask(saved_default_daemon_mask);
    return true;
}

void NDM_U::ClientDisconnected(std::shared_ptr<Kernel::ServerSession> server_session) {
    const auto session = session_suspensions.find(server_session);
    if (session != session_suspensions.end()) {
        for (std::size_t index = 0; index < session->second.size(); ++index) {
            if (session->second[index] != 0) {
                --daemon_suspend_counter[index];
                UpdateDaemonStatus(index);
            }
        }
        session_suspensions.erase(session);
    }
    RestoreDefaultDaemons(server_session);
    const auto pid = session_pids.find(server_session);
    if (pid != session_pids.end()) {
        if (pid->second != 0 && state_lock_pid == pid->second) {
            state_lock_pid = 0;
            state_lock_count = 0;
            daemon_lock_enabled = false;
        }
        if (pid->second != 0 && exclusive_owner_pid == pid->second) {
            const Result result = SetExclusiveState(pid->second, ExclusiveState::None);
            if (result.IsError()) {
                LOG_WARNING(Service_NDM,
                            "Failed to release exclusive state on disconnect: 0x{:08X}",
                            result.raw);
            }
        }
        session_pids.erase(pid);
    }
    ServiceFramework::ClientDisconnected(std::move(server_session));
}

void NDM_U::OverrideDefaultDaemons(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const u8 bit_mask = static_cast<u8>(rp.Pop<u32>());
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    if (default_daemon_override_owner && default_daemon_override_owner != ctx.Session()) {
        LOG_WARNING(Service_NDM, "Default daemon mask is owned by another session");
        rb.Push(Result{0xC8A06809});
        return;
    }
    if (!default_daemon_override_owner) {
        saved_default_daemon_mask = static_cast<u8>(default_daemon_bit_mask);
        default_daemon_override_owner = ctx.Session();
    }
    SetDefaultDaemonMask(bit_mask);
    rb.Push(ResultSuccess);
    LOG_WARNING(Service_NDM, "(STUBBED) daemon scheduling, bit_mask=0x{:02X}", bit_mask);
}

void NDM_U::ResetDefaultDaemons(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    if (!RestoreDefaultDaemons(ctx.Session())) {
        LOG_WARNING(Service_NDM, "Session does not own the default daemon override");
        rb.Push(Result{0xC8A0680E});
        return;
    }
    rb.Push(ResultSuccess);
    LOG_WARNING(Service_NDM, "(STUBBED) daemon scheduling");
}

void NDM_U::GetDefaultDaemons(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.PushEnum(default_daemon_bit_mask);
    LOG_WARNING(Service_NDM, "(STUBBED)");
}

void NDM_U::ClearHalfAwakeMacFilter(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(ResultSuccess);
    LOG_WARNING(Service_NDM, "(STUBBED)");
}

NDM_U::NDM_U() : ServiceFramework("ndm:u", 6) {
    static const FunctionInfo functions[] = {
        // clang-format off
        {0x0001, &NDM_U::EnterExclusiveState, "EnterExclusiveState"},
        {0x0002, &NDM_U::LeaveExclusiveState, "LeaveExclusiveState"},
        {0x0003, &NDM_U::QueryExclusiveMode, "QueryExclusiveMode"},
        {0x0004, &NDM_U::LockState, "LockState"},
        {0x0005, &NDM_U::UnlockState, "UnlockState"},
        {0x0006, &NDM_U::SuspendDaemons, "SuspendDaemons"},
        {0x0007, &NDM_U::ResumeDaemons, "ResumeDaemons"},
        {0x0008, &NDM_U::SuspendScheduler, "SuspendScheduler"},
        {0x0009, &NDM_U::ResumeScheduler, "ResumeScheduler"},
        {0x000A, nullptr, "GetCurrentState"},
        {0x000B, nullptr, "GetTargetState"},
        {0x000C, nullptr, "<Stubbed>"},
        {0x000D, &NDM_U::QueryStatus, "QueryStatus"},
        {0x000E, &NDM_U::GetDaemonDisableCount, "GetDaemonDisableCount"},
        {0x000F, &NDM_U::GetSchedulerDisableCount, "GetSchedulerDisableCount"},
        {0x0010, &NDM_U::SetScanInterval, "SetScanInterval"},
        {0x0011, &NDM_U::GetScanInterval, "GetScanInterval"},
        {0x0012, &NDM_U::SetRetryInterval, "SetRetryInterval"},
        {0x0013, &NDM_U::GetRetryInterval, "GetRetryInterval"},
        {0x0014, &NDM_U::OverrideDefaultDaemons, "OverrideDefaultDaemons"},
        {0x0015, &NDM_U::ResetDefaultDaemons, "ResetDefaultDaemons"},
        {0x0016, &NDM_U::GetDefaultDaemons, "GetDefaultDaemons"},
        {0x0017, &NDM_U::ClearHalfAwakeMacFilter, "ClearHalfAwakeMacFilter"},
        // clang-format on
    };
    RegisterHandlers(functions);
}

void InstallInterfaces(Core::System& system) {
    auto& service_manager = system.ServiceManager();
    std::make_shared<NDM_U>()->InstallAsService(service_manager);
}

} // namespace Service::NDM
