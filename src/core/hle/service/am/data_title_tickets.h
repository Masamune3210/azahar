// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <map>
#include "common/common_types.h"

namespace Service::AM {

constexpr bool IsDataTitleId(u64 title_id) {
    const u32 high = static_cast<u32>(title_id >> 32);
    return high == 0x0004008C || high == 0x0004000D;
}

inline u32 CountDataTitleTickets(const std::multimap<u64, u64>& tickets, u64 title_id) {
    return static_cast<u32>(tickets.count(title_id));
}

} // namespace Service::AM
