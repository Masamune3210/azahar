// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <array>
#include <cstring>
#include <span>
#include <vector>
#include "common/common_types.h"
#include "common/swap.h"

namespace Service::AM {

using DemoLaunchInfo = std::array<u8, 16>;

// Parses the native AM system-save database. Entries identify titles by their low 48 bits.
inline bool ReadDemoLaunchInfos(std::span<const u8> database, std::span<const u64_le> title_ids,
                                std::vector<DemoLaunchInfo>& infos) {
    constexpr std::size_t header_size = 8;
    constexpr std::size_t entry_size = 8;
    constexpr std::size_t record_offset = 0x8008;
    constexpr std::size_t max_entries = 0x1000;
    if (database.size() < header_size) {
        return false;
    }

    u16_le entry_count{};
    std::memcpy(&entry_count, database.data() + 6, sizeof(entry_count));
    const std::size_t count = entry_count;
    if (count > max_entries ||
        (count != 0 && database.size() < record_offset + count * entry_size)) {
        return false;
    }

    infos.assign(title_ids.size(), {});
    for (std::size_t i = 0; i < count; ++i) {
        u32_le title_low{};
        u16_le title_high{};
        u16_le type{};
        const u8* entry = database.data() + header_size + i * entry_size;
        std::memcpy(&title_low, entry, sizeof(title_low));
        std::memcpy(&title_high, entry + 4, sizeof(title_high));
        std::memcpy(&type, entry + 6, sizeof(type));
        if (type != 0) {
            continue;
        }
        const u64 title_id = static_cast<u64>(static_cast<u32>(title_low)) |
                             (static_cast<u64>(static_cast<u16>(title_high)) << 32);
        for (std::size_t j = 0; j < title_ids.size(); ++j) {
            if ((static_cast<u64>(title_ids[j]) & 0x0000FFFFFFFFFFFFULL) == title_id) {
                infos[j][0] |= 8;
                infos[j][1] = database[record_offset + i * entry_size];
            }
        }
    }
    return true;
}

} // namespace Service::AM
