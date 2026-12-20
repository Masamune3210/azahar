// Copyright 2015-2026 Citra Emulator Project / Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <memory>
#include <vector>
#include "common/common_types.h"
#include "core/hle/ipc_helpers.h"
#include "core/hle/service/service.h"

namespace Core {
class System;
}

namespace Service::PTM {

/// Id of the SharedExtData archive used by the PTM process
constexpr std::array<u8, 12> ptm_shared_extdata_id = {0, 0, 0, 0, 0x0B, 0, 0, 0xF0, 0, 0, 0, 0};

/// Charge levels used by PTM functions
enum class ChargeLevels : u8 {
    CriticalBattery = 1,
    LowBattery = 2,
    HalfFull = 3,
    MostlyFull = 4,
    CompletelyFull = 5,
};

/**
 * Represents the gamecoin file structure in the SharedExtData archive
 * More information in 3dbrew
 * (http://www.3dbrew.org/wiki/Extdata#Shared_Extdata_0xf000000b_gamecoin.dat)
 */
struct GameCoin {
    u32 magic;               ///< Magic number: 0x4F00
    u16 total_coins;         ///< Total Play Coins
    u16 total_coins_on_date; ///< Total Play Coins obtained on the date stored below.
    u32 step_count;          ///< Total step count at the time a new Play Coin was obtained.
    u32 last_step_count;     ///< Step count for the day the last Play Coin was obtained
    u16 year;
    u8 month;
    u8 day;
};

/**
 * Represents one 0xC-byte entry in PTM SystemSaveData /PlayHistory.dat.
 * The low nibble of info_timestamp is the event type; the high 28 bits are minutes since
 * 2000-01-01.
 */
struct PlayHistoryEntry {
    u32_le title_id_high;
    u32_le title_id_low;
    u32_le info_timestamp;
};
static_assert(sizeof(PlayHistoryEntry) == 0xC, "PlayHistoryEntry size is wrong");

void CheckNew3DS(IPC::RequestBuilder& rb);

class Module final {
public:
    explicit Module(Core::System& system_);
    ~Module() = default;

    static u16 GetPlayCoins();
    static void SetPlayCoins(u16 play_coins);
    void RecordPlayEvent(u64 title_id, u32 event_type);

    void UpdateSharedPage();

    class Interface : public ServiceFramework<Interface> {
    public:
        Interface(std::shared_ptr<Module> ptm, const char* name, u32 max_session);

        std::shared_ptr<Module> GetModule() const;

    protected:
        /**
         * PTM::GetAdapterState service function
         *  Outputs:
         *      1 : Result of function, 0 on success, otherwise error code
         *      2 : Output of function, 0 = external power disconnected,
         *          1 = external power connected.
         */
        void GetAdapterState(Kernel::HLERequestContext& ctx);

        /**
         * PTM::GetShellState service function.
         *  Outputs:
         *      1 : Result of function, 0 on success, otherwise error code
         *      2 : Whether the 3DS's physical shell casing is open (1) or closed (0)
         */
        void GetShellState(Kernel::HLERequestContext& ctx);

        /**
         * PTM::GetBatteryLevel service function
         *  Outputs:
         *      1 : Result of function, 0 on success, otherwise error code
         *      2 : Battery level, 5 = completely full battery, 4 = mostly full battery,
         *          3 = half full battery, 2 =  low battery, 1 = critical battery.
         */
        void GetBatteryLevel(Kernel::HLERequestContext& ctx);

        /**
         * PTM::GetBatteryChargeState service function
         *  Outputs:
         *      1 : Result of function, 0 on success, otherwise error code
         *      2 : Output of function, 0 = not charging, 1 = charging.
         */
        void GetBatteryChargeState(Kernel::HLERequestContext& ctx);

        /**
         * PTM::GetPedometerState service function
         *  Outputs:
         *      1 : Result of function, 0 on success, otherwise error code
         *      2 : Output of function, 0 = not counting steps, 1 = counting steps.
         */
        void GetPedometerState(Kernel::HLERequestContext& ctx);

        void RegisterAlarmClient(Kernel::HLERequestContext& ctx);

        /**
         * PTM::GetStepHistory service function
         *  Inputs:
         *      1 : Number of hours
         *    2-3 : Start time
         *      4 : Buffer mapping descriptor
         *      5 : (short*) Buffer for step counts
         *  Outputs:
         *      1 : Result of function, 0 on success, otherwise error code
         */
        void GetStepHistory(Kernel::HLERequestContext& ctx);

        void GetStepHistoryAll(Kernel::HLERequestContext& ctx);

        /**
         * PTM::GetTotalStepCount service function
         *  Outputs:
         *      1 : Result of function, 0 on success, otherwise error code
         *      2 : Output of function, * = total step count
         */
        void GetTotalStepCount(Kernel::HLERequestContext& ctx);

        /**
         * PTM::GetSoftwareClosedFlag service function
         *  Outputs:
         *      1: Result code, 0 on success, otherwise error code
         *      2: Whether or not the "software closed" dialog was requested by the last FIRM
         *         and should be displayed.
         */
        void GetSoftwareClosedFlag(Kernel::HLERequestContext& ctx);

        /**
         * PTM::CheckNew3DS service function
         *  Outputs:
         *      1: Result code, 0 on success, otherwise error code
         *      2: u8 output: 0 = Old3DS, 1 = New3DS.
         */
        void CheckNew3DS(Kernel::HLERequestContext& ctx);

        void SetInfoLEDPattern(Kernel::HLERequestContext& ctx);

        void SetInfoLEDPatternHeader(Kernel::HLERequestContext& ctx);

        void GetInfoLEDStatus(Kernel::HLERequestContext& ctx);

        void SetBatteryEmptyLEDPattern(Kernel::HLERequestContext& ctx);

        void IsShutdownByBatteryEmpty(Kernel::HLERequestContext& ctx);

        /**
         * PTM::ConfigureNew3DSCPU service function
         *  Inputs:
         *      1 : u32 config bitfield
         *            bit 0 = clock rate (0 = 268 MHz, 1 = 804 MHz)
         *            bit 1 = L2 cache  (0 = disabled, 1 = enabled)
         *  Outputs:
         *      1 : Result code
         */
        void ConfigureNew3DSCPU(Kernel::HLERequestContext& ctx);

        /**
         * PTM::GetSystemTime service function
         *  Outputs:
         *      1: Result code, 0 on success, otherwise error code
         *      2-3: Time since 01/01/2020.
         */
        void GetSystemTime(Kernel::HLERequestContext& ctx);

        void GetPlayHistory(Kernel::HLERequestContext& ctx);

        void GetPlayHistoryStart(Kernel::HLERequestContext& ctx);

        void GetPlayHistoryLength(Kernel::HLERequestContext& ctx);

        void ClearPlayHistory(Kernel::HLERequestContext& ctx);

        void CalcPlayHistoryStart(Kernel::HLERequestContext& ctx);

        void NotifyPlayEvent(Kernel::HLERequestContext& ctx);

        void ClearSoftwareClosedFlag(Kernel::HLERequestContext& ctx);

    protected:
        std::shared_ptr<Module> ptm;
    };

private:
    Core::System& system;

    bool shell_open = true;
    bool battery_charger_connected = false;
    bool battery_is_charging = false;
    ChargeLevels charge_level = ChargeLevels::CompletelyFull;
    bool pedometer_is_counting = false;

    Core::TimingEventType* update_shared_page_event{};

    void EnsurePlayHistoryLoaded();
    void PersistPlayHistoryData() const;
    std::vector<PlayHistoryEntry> GetPlayHistoryEntries(u32 start_index, u32 count);
    u32 GetPlayHistoryStart();
    u32 GetPlayHistoryLength();
    u32 CalcPlayHistoryStart(u32 start, s32 entries);
    void ClearPlayHistory();
    void NotifyPlayEvent(u64 title_id, u32 event_type);

    std::vector<PlayHistoryEntry> play_history_entries;
    u32 play_history_start_index = 0;
    u32 play_history_total_entries = 0;
    bool play_history_loaded = false;

    template <class Archive>
    void serialize(Archive& ar, const unsigned int);
    friend class boost::serialization::access;
};

void InstallInterfaces(Core::System& system);

std::shared_ptr<Module> GetModule(Core::System& system);

} // namespace Service::PTM

BOOST_CLASS_EXPORT_KEY(Service::PTM::Module)
SERVICE_CONSTRUCT(Service::PTM::Module)
