// Copyright 2016-2025 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include "common/archives.h"
#include "common/file_util.h"
#include "core/core.h"
#include "core/file_sys/archive_systemsavedata.h"
#include "core/hle/ipc_helpers.h"
#include "core/hle/kernel/shared_memory.h"
#include "core/hle/service/act/act.h"
#include "core/hle/service/act/act_a.h"
#include "core/hle/service/act/act_errors.h"
#include "core/hle/service/act/act_u.h"

SERIALIZE_EXPORT_IMPL(Service::ACT::Module)
SERVICE_CONSTRUCT_IMPL(Service::ACT::Module)

namespace Service::ACT {

Module::Module(Core::System& system_) : system(system_) {}

Module::Interface::Interface(std::shared_ptr<Module> act, const char* name)
    : ServiceFramework(name, 3), act(std::move(act)) {}

Module::Interface::~Interface() = default;

void Module::Interface::Initialize(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const auto sdk_version = rp.Pop<u32>();
    const auto shared_memory_size = rp.Pop<u32>();
    const auto caller_pid = rp.PopPID();
    [[maybe_unused]] const auto shared_memory = rp.PopObject<Kernel::SharedMemory>();

    LOG_DEBUG(Service_ACT,
              "(STUBBED) called sdk_version={:08X}, shared_memory_size={:08X}, caller_pid={}",
              sdk_version, shared_memory_size, caller_pid);

    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(ResultSuccess);
}

void Module::Interface::GetErrorCode(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const auto result = rp.Pop<Result>();

    LOG_DEBUG(Service_ACT, "called result={:08X}", result.raw);

    const u32 error_code = GetACTErrorCode(result);

    IPC::RequestBuilder rb = rp.MakeBuilder(2, 0);
    rb.Push(ResultSuccess);
    rb.Push(error_code);
}

void Module::Interface::GetCommonInfo(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const auto size = rp.Pop<u32>();
    const auto block_id = rp.Pop<u32>();
    auto& output = rp.PopMappedBuffer();

    const auto reply = [&](Result result) {
        IPC::RequestBuilder rb = rp.MakeBuilder(1, 2);
        rb.Push(result);
        rb.PushMappedBuffer(output);
    };
    if (block_id < 1 || block_id > 3) {
        reply(UnimplementedFunction(ErrorModule::ACT));
        return;
    }
    if (size != 1 || output.GetSize() < size) {
        reply(Result(ErrorDescription::InvalidSize, ErrorModule::ACT,
                     ErrorSummary::InvalidArgument, ErrorLevel::Permanent));
        return;
    }

    const auto root = FileSys::GetSystemSaveDataPath(
        FileSys::GetSystemSaveDataContainerPath(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir)),
        FileSys::ConstructSystemSaveDataBinaryPath(0, 0x00010038));
    FileUtil::IOFile file(root + "common.dat", "rb");
    const Result missing(ErrorDescription::NotInitialized, ErrorModule::ACT,
                         ErrorSummary::InvalidState, ErrorLevel::Permanent);
    if (!file.IsOpen() || file.GetSize() > 65536) {
        reply(missing);
        return;
    }
    std::string data(static_cast<std::size_t>(file.GetSize()), '\0');
    if (file.ReadBytes(data.data(), data.size()) != data.size() ||
        !data.starts_with("AccountManager_20120607\n")) {
        reply(missing);
        return;
    }

    const auto property = [&data](std::string_view key) -> std::string_view {
        const auto pos = data.find(key);
        if (pos == std::string::npos || (pos != 0 && data[pos - 1] != '\n')) {
            return {};
        }
        const auto start = pos + key.size();
        return std::string_view(data).substr(start, data.find_first_of("\r\n", start) - start);
    };
    auto list = property("PersistentIdList=");
    const auto default_id = property("DefaultAccountPersistentId=");
    std::array<std::string_view, 8> slots{};
    for (auto& slot : slots) {
        const auto end = list.find("\\0");
        if (end == std::string_view::npos) {
            reply(missing);
            return;
        }
        slot = list.substr(0, end);
        list.remove_prefix(end + 2);
    }
    const auto count = std::count_if(slots.begin(), slots.end(), [](auto id) {
        return !id.empty() && id != "0" && id != "00000000";
    });
    u8 value{};
    if (block_id == 1) {
        value = static_cast<u8>(count);
    } else {
        const auto it = std::find(slots.begin(), slots.end(), default_id);
        if (default_id.empty() || default_id == "0" || default_id == "00000000" ||
            it == slots.end()) {
            reply(missing);
            return;
        }
        // HLE does not yet support loading a different current account.
        // Until then, the current account is the saved default account.
        value = static_cast<u8>(it - slots.begin() + 1);
    }
    output.Write(&value, 0, sizeof(value));
    reply(ResultSuccess);
}

void Module::Interface::GetAccountInfo(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const auto account_slot = rp.Pop<u8>();
    const auto size = rp.Pop<u32>();
    const auto block_id = rp.Pop<u32>();
    [[maybe_unused]] auto output_buffer = rp.PopMappedBuffer();

    LOG_DEBUG(Service_ACT, "(STUBBED) called account_slot={:02X}, size={:08X}, block_id={:08X}",
              account_slot, size, block_id);

    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(ResultSuccess);
}

template <class Archive>
void Module::serialize(Archive& ar, const unsigned int) {
    DEBUG_SERIALIZATION_POINT;
}
SERIALIZE_IMPL(Module)

void InstallInterfaces(Core::System& system) {
    auto& service_manager = system.ServiceManager();
    auto act = std::make_shared<Module>(system);
    std::make_shared<ACT_A>(act)->InstallAsService(service_manager);
    std::make_shared<ACT_U>(act)->InstallAsService(service_manager);
}

} // namespace Service::ACT
