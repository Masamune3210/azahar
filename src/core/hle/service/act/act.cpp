// Copyright 2016-2025 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include <array>
#include <charconv>
#include <iterator>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <fmt/format.h>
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
namespace {

constexpr std::string_view AccountStateHeader = "Azahar ACT account state v1\n";
constexpr std::string_view CommonDataHeader = "AccountManager_20120607\n";

std::string GetACTSaveRoot() {
    return FileSys::GetSystemSaveDataPath(
        FileSys::GetSystemSaveDataContainerPath(FileUtil::GetUserPath(FileUtil::UserPath::NANDDir)),
        FileSys::ConstructSystemSaveDataBinaryPath(0, 0x00010038));
}

std::string_view GetProperty(std::string_view data, std::string_view key) {
    const auto position = data.find(key);
    if (position == std::string_view::npos || (position != 0 && data[position - 1] != '\n')) {
        return {};
    }
    const auto start = position + key.size();
    const auto end = data.find_first_of("\r\n", start);
    return data.substr(start, end == std::string_view::npos ? data.size() - start : end - start);
}

bool ParseU32(std::string_view value, u32& result, int base = 10) {
    if (value.empty()) {
        return false;
    }
    const auto [end, error] =
        std::from_chars(value.data(), value.data() + value.size(), result, base);
    return error == std::errc{} && end == value.data() + value.size();
}

Result ACTFileError() {
    return Result(static_cast<ErrorDescription>(ErrDescriptions::FileIOError), ErrorModule::ACT,
                  ErrorSummary::Internal, ErrorLevel::Permanent);
}

Result ACTAccountError(u32 description, ErrorSummary summary = ErrorSummary::InvalidState) {
    return Result(description, ErrorModule::ACT, summary, ErrorLevel::Permanent);
}

Result ACTNotInitialized() {
    return Result(ErrorDescription::NotInitialized, ErrorModule::ACT, ErrorSummary::InvalidState,
                  ErrorLevel::Permanent);
}

} // namespace

Module::Module(Core::System& system_) : system(system_) {}

Result Module::InitializeAccountState() {
    std::scoped_lock lock(account_mutex);
    return LoadAccountStateLocked();
}

Result Module::LoadAccountStateLocked() {
    if (accounts_loaded) {
        return ResultSuccess;
    }

    const auto state_path = GetACTSaveRoot() + "azahar_accounts.dat";
    if (FileUtil::Exists(state_path)) {
        FileUtil::IOFile file(state_path, "rb");
        if (!file.IsOpen() || file.GetSize() > 4096) {
            return ACTFileError();
        }
        std::string data(static_cast<std::size_t>(file.GetSize()), '\0');
        if (file.ReadBytes(data.data(), data.size()) != data.size()) {
            return ACTFileError();
        }

        std::istringstream input(data);
        std::string line;
        const auto read_field = [&input, &line](std::string_view key, std::string_view& value) {
            if (!std::getline(input, line)) {
                return false;
            }
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            if (!line.starts_with(key)) {
                return false;
            }
            value = std::string_view(line).substr(key.size());
            return true;
        };
        if (!std::getline(input, line) ||
            line != AccountStateHeader.substr(0, AccountStateHeader.size() - 1)) {
            return ACTAccountError(ErrDescriptions::FileVersionMismatch,
                                   ErrorSummary::InvalidArgument);
        }

        std::string_view field;
        u32 loaded_next_id{};
        u32 loaded_default_id{};
        if (!read_field("NextPersistentId=", field) || !ParseU32(field, loaded_next_id) ||
            loaded_next_id == 0 || !read_field("DefaultAccountPersistentId=", field) ||
            !ParseU32(field, loaded_default_id)) {
            return ACTAccountError(ErrDescriptions::InvalidFormat, ErrorSummary::InvalidArgument);
        }

        std::array<AccountSlot, 8> loaded_slots{};
        for (std::size_t i = 0; i < loaded_slots.size(); ++i) {
            const std::string key = "AccountSlot" + std::to_string(i) + "=";
            if (!read_field(key, field)) {
                return ACTAccountError(ErrDescriptions::InvalidFormat,
                                       ErrorSummary::InvalidArgument);
            }
            const auto separator = field.find(',');
            u32 persistent_id{};
            u32 committed{};
            if (separator == std::string_view::npos ||
                !ParseU32(field.substr(0, separator), persistent_id) ||
                !ParseU32(field.substr(separator + 1), committed) || committed > 1 ||
                (persistent_id == 0 && committed != 0)) {
                return ACTAccountError(ErrDescriptions::InvalidFormat,
                                       ErrorSummary::InvalidArgument);
            }
            loaded_slots[i] = {persistent_id, committed != 0};
            if (persistent_id != 0) {
                for (std::size_t previous = 0; previous < i; ++previous) {
                    if (loaded_slots[previous].persistent_id == persistent_id) {
                        return ACTAccountError(ErrDescriptions::InvalidFormat,
                                               ErrorSummary::InvalidArgument);
                    }
                }
            }
        }
        while (std::getline(input, line)) {
            if (!line.empty() && line != "\r") {
                return ACTAccountError(ErrDescriptions::InvalidFormat,
                                       ErrorSummary::InvalidArgument);
            }
        }

        account_slots = loaded_slots;
        next_persistent_id = loaded_next_id;
        default_account_id = loaded_default_id;
        savedata_available = true;
        bool removed_uncommitted{};
        for (auto& slot : account_slots) {
            if (slot.persistent_id != 0 && !slot.committed) {
                slot = {};
                removed_uncommitted = true;
            }
        }
        if (removed_uncommitted) {
            const Result save_result = SaveAccountStateLocked();
            if (save_result.IsError()) {
                return save_result;
            }
        }
        accounts_loaded = true;
        return ResultSuccess;
    }

    const auto common_path = GetACTSaveRoot() + "common.dat";
    if (FileUtil::Exists(common_path)) {
        FileUtil::IOFile file(common_path, "rb");
        if (!file.IsOpen() || file.GetSize() > 65536) {
            return ACTNotInitialized();
        }
        std::string data(static_cast<std::size_t>(file.GetSize()), '\0');
        if (file.ReadBytes(data.data(), data.size()) != data.size() ||
            !data.starts_with(CommonDataHeader)) {
            return ACTNotInitialized();
        }
        auto list = GetProperty(data, "PersistentIdList=");
        const auto default_id = GetProperty(data, "DefaultAccountPersistentId=");
        std::array<AccountSlot, 8> loaded_slots{};
        const auto save_root = GetACTSaveRoot();
        for (auto& slot : loaded_slots) {
            const auto end = list.find("\\0");
            if (end == std::string_view::npos) {
                return ACTNotInitialized();
            }
            const auto text_id = list.substr(0, end);
            u32 persistent_id{};
            if (text_id.empty() || !ParseU32(text_id, persistent_id, 16)) {
                return ACTNotInitialized();
            }
            slot = {persistent_id, persistent_id != 0};
            list.remove_prefix(end + 2);

            if (slot.persistent_id == 0) {
                continue;
            }
            const auto account_path =
                save_root + fmt::format("{:08x}/account.dat", slot.persistent_id);
            if (!FileUtil::Exists(account_path)) {
                continue;
            }
            FileUtil::IOFile account_file(account_path, "rb");
            if (!account_file.IsOpen() || account_file.GetSize() > 65536) {
                return ACTFileError();
            }
            std::string account_data(static_cast<std::size_t>(account_file.GetSize()), '\0');
            if (account_file.ReadBytes(account_data.data(), account_data.size()) !=
                account_data.size()) {
                return ACTFileError();
            }
            const auto stored_id = GetProperty(account_data, "PersistentId=");
            const auto committed = GetProperty(account_data, "IsCommitted=");
            u32 loaded_id{};
            u32 loaded_committed{};
            if (!ParseU32(stored_id, loaded_id, 16) || loaded_id != slot.persistent_id ||
                !ParseU32(committed, loaded_committed, 16)) {
                return ACTAccountError(ErrDescriptions::InvalidFormat,
                                       ErrorSummary::InvalidArgument);
            }
            slot.committed = loaded_committed != 0;
        }
        u32 loaded_default_id{};
        if (!default_id.empty() && !ParseU32(default_id, loaded_default_id, 16)) {
            return ACTNotInitialized();
        }
        account_slots = loaded_slots;
        default_account_id = loaded_default_id;
        for (auto& slot : account_slots) {
            if (slot.persistent_id != 0 && !slot.committed) {
                slot = {};
            }
            if (slot.persistent_id >= next_persistent_id &&
                slot.persistent_id != std::numeric_limits<u32>::max()) {
                next_persistent_id = slot.persistent_id + 1;
            }
        }
        savedata_available = true;
    }

    accounts_loaded = true;
    return ResultSuccess;
}

Result Module::SaveAccountStateLocked() const {
    const auto path = GetACTSaveRoot() + "azahar_accounts.dat";
    const auto temporary_path = path + ".tmp";
    if (!FileUtil::CreateFullPath(temporary_path)) {
        return ACTFileError();
    }

    std::string data(AccountStateHeader);
    data += "NextPersistentId=" + std::to_string(next_persistent_id) + "\n";
    data += "DefaultAccountPersistentId=" + std::to_string(default_account_id) + "\n";
    for (std::size_t i = 0; i < account_slots.size(); ++i) {
        data += "AccountSlot" + std::to_string(i) + "=" +
                std::to_string(account_slots[i].persistent_id) + "," +
                (account_slots[i].committed ? "1\n" : "0\n");
    }

    {
        FileUtil::IOFile file(temporary_path, "wb");
        if (!file.IsOpen() || file.WriteBytes(data.data(), data.size()) != data.size() ||
            !file.Flush()) {
            FileUtil::Delete(temporary_path);
            return ACTFileError();
        }
    }
    if (!FileUtil::Rename(temporary_path, path)) {
        FileUtil::Delete(temporary_path);
        return ACTFileError();
    }
    return ResultSuccess;
}

Result Module::CreateConsoleAccount() {
    std::scoped_lock lock(account_mutex);
    Result result = LoadAccountStateLocked();
    if (result.IsError()) {
        return result;
    }

    const auto free_slot =
        std::find_if(account_slots.begin(), account_slots.end(),
                     [](const AccountSlot& slot) { return slot.persistent_id == 0; });
    if (free_slot == account_slots.end()) {
        return ACTAccountError(ErrDescriptions::SlotsFull, ErrorSummary::OutOfResource);
    }

    const u32 previous_next_id = next_persistent_id;
    const bool previous_savedata_available = savedata_available;
    u32 persistent_id = next_persistent_id;
    for (std::size_t attempt = 0; attempt <= account_slots.size(); ++attempt) {
        if (persistent_id == 0) {
            persistent_id = 1;
        }
        const bool duplicate = std::any_of(account_slots.begin(), account_slots.end(),
                                           [persistent_id](const AccountSlot& slot) {
                                               return slot.persistent_id == persistent_id;
                                           });
        if (!duplicate) {
            break;
        }
        ++persistent_id;
    }
    if (std::any_of(account_slots.begin(), account_slots.end(),
                    [persistent_id](const AccountSlot& slot) {
                        return slot.persistent_id == persistent_id;
                    })) {
        return ACTAccountError(ErrDescriptions::SlotsFull, ErrorSummary::OutOfResource);
    }

    *free_slot = {persistent_id, false};
    next_persistent_id = persistent_id + 1;
    if (next_persistent_id == 0) {
        next_persistent_id = 1;
    }
    savedata_available = true;
    result = SaveAccountStateLocked();
    if (result.IsError()) {
        *free_slot = {};
        next_persistent_id = previous_next_id;
        savedata_available = previous_savedata_available;
    }
    return result;
}

Result Module::CommitConsoleAccount(u8 slot_number) {
    std::scoped_lock lock(account_mutex);
    Result result = LoadAccountStateLocked();
    if (result.IsError()) {
        return result;
    }
    if (slot_number == 0 || slot_number > account_slots.size() ||
        account_slots[slot_number - 1].persistent_id == 0) {
        return ACTAccountError(ErrDescriptions::AccountNotFound, ErrorSummary::NotFound);
    }

    auto& slot = account_slots[slot_number - 1];
    const bool was_committed = slot.committed;
    slot.committed = true;
    result = SaveAccountStateLocked();
    if (result.IsError()) {
        slot.committed = was_committed;
    }
    return result;
}

Result Module::LoadConsoleAccount(u32 slot_number) {
    std::scoped_lock lock(account_mutex);
    Result result = LoadAccountStateLocked();
    if (result.IsError()) {
        return result;
    }
    if (slot_number == 0 || slot_number > account_slots.size() ||
        account_slots[slot_number - 1].persistent_id == 0) {
        return ACTAccountError(ErrDescriptions::AccountNotFound, ErrorSummary::NotFound);
    }

    loaded_account_id = account_slots[slot_number - 1].persistent_id;
    return ResultSuccess;
}

Result Module::UnloadConsoleAccount() {
    std::scoped_lock lock(account_mutex);
    loaded_account_id = 0;
    return ResultSuccess;
}

Result Module::SetDefaultAccount(u8 slot_number) {
    std::scoped_lock lock(account_mutex);
    Result result = LoadAccountStateLocked();
    if (result.IsError()) {
        return result;
    }
    if (slot_number == 0 || slot_number > account_slots.size() ||
        account_slots[slot_number - 1].persistent_id == 0) {
        return ACTAccountError(ErrDescriptions::AccountNotFound, ErrorSummary::NotFound);
    }

    const u32 previous_default_id = default_account_id;
    default_account_id = account_slots[slot_number - 1].persistent_id;
    result = SaveAccountStateLocked();
    if (result.IsError()) {
        default_account_id = previous_default_id;
    }
    return result;
}

Result Module::GetCommonInfoValue(u32 block_id, u8& value) {
    std::scoped_lock lock(account_mutex);
    const Result result = LoadAccountStateLocked();
    if (result.IsError()) {
        return result;
    }
    if (!savedata_available) {
        return ACTNotInitialized();
    }

    if (block_id == 1) {
        value = static_cast<u8>(
            std::count_if(account_slots.begin(), account_slots.end(),
                          [](const AccountSlot& slot) { return slot.persistent_id != 0; }));
        return ResultSuccess;
    }

    const auto default_slot =
        std::find_if(account_slots.begin(), account_slots.end(), [this](const auto& slot) {
            return slot.persistent_id == default_account_id && slot.persistent_id != 0;
        });
    if (default_slot == account_slots.end()) {
        return ACTNotInitialized();
    }
    value = static_cast<u8>(std::distance(account_slots.begin(), default_slot) + 1);
    return ResultSuccess;
}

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
    rb.Push(act->InitializeAccountState());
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
        reply(Result(ErrorDescription::InvalidSize, ErrorModule::ACT, ErrorSummary::InvalidArgument,
                     ErrorLevel::Permanent));
        return;
    }

    u8 value{};
    const Result result = act->GetCommonInfoValue(block_id, value);
    if (result.IsError()) {
        reply(result);
        return;
    }
    output.Write(&value, 0, sizeof(value));
    reply(ResultSuccess);
}

void Module::Interface::CreateConsoleAccount(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const Result result = act->CreateConsoleAccount();
    LOG_DEBUG(Service_ACT, "called result={:08X}", result.raw);
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(result);
}

void Module::Interface::CommitConsoleAccount(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const auto account_slot = rp.Pop<u8>();
    const Result result = act->CommitConsoleAccount(account_slot);
    LOG_DEBUG(Service_ACT, "called account_slot={:02X}, result={:08X}", account_slot, result.raw);
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(result);
}

void Module::Interface::LoadConsoleAccount(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const auto account_slot = rp.Pop<u32>();
    const Result result = act->LoadConsoleAccount(account_slot);
    LOG_DEBUG(Service_ACT, "called account_slot={:08X}, result={:08X}", account_slot, result.raw);
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(result);
}

void Module::Interface::SetDefaultAccount(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const auto account_slot = rp.Pop<u8>();
    const Result result = act->SetDefaultAccount(account_slot);
    LOG_DEBUG(Service_ACT, "called account_slot={:02X}, result={:08X}", account_slot, result.raw);
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(result);
}

void Module::Interface::UnloadConsoleAccount(Kernel::HLERequestContext& ctx) {
    IPC::RequestParser rp(ctx);
    const Result result = act->UnloadConsoleAccount();
    LOG_DEBUG(Service_ACT, "called result={:08X}", result.raw);
    IPC::RequestBuilder rb = rp.MakeBuilder(1, 0);
    rb.Push(result);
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
    ar & next_persistent_id;
    ar & default_account_id;
    ar & loaded_account_id;
    ar & accounts_loaded;
    ar & savedata_available;
    for (auto& slot : account_slots) {
        ar & slot.persistent_id;
        ar & slot.committed;
    }
}
SERIALIZE_IMPL(Module)

void InstallInterfaces(Core::System& system) {
    auto& service_manager = system.ServiceManager();
    auto act = std::make_shared<Module>(system);
    std::make_shared<ACT_A>(act)->InstallAsService(service_manager);
    std::make_shared<ACT_U>(act)->InstallAsService(service_manager);
}

} // namespace Service::ACT
