// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>
#include <vector>
#include "common/common_types.h"

namespace Service::AM {

struct ItemRightsPage {
    u32 total = 0;
    u32 written = 0;
    std::vector<u8> records;
};

constexpr std::array<std::size_t, 7> ITEM_RIGHTS_INPUT_SIZES{0, 20, 24, 132, 8, 16, 24};
constexpr std::array<std::size_t, 7> ITEM_RIGHTS_OUTPUT_SIZES{0, 20, 24, 130, 12, 16, 24};

inline u32 ItemRightsReadBE(std::span<const u8> data, std::size_t offset, std::size_t size) {
    u32 result = 0;
    for (std::size_t i = 0; i < size; ++i) {
        result = (result << 8) | data[offset + i];
    }
    return result;
}

inline void ItemRightsWriteLE(std::span<u8> data, std::size_t offset, u32 value, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        data[offset + i] = static_cast<u8>(value >> (8 * i));
    }
}

inline bool ReadItemRights(std::span<const u8> index, u32 type, u32 offset, u32 buffer_size,
                           ItemRightsPage& result) {
    result = {};
    if (type == 0 || type >= ITEM_RIGHTS_INPUT_SIZES.size()) {
        return false;
    }
    const std::size_t output_size = ITEM_RIGHTS_OUTPUT_SIZES[type];
    if (buffer_size % output_size != 0) {
        return false;
    }
    if (buffer_size == 0) {
        return true;
    }
    if (index.size() < 20 || ItemRightsReadBE(index, 0, 2) != 1 ||
        ItemRightsReadBE(index, 2, 2) != 20 || ItemRightsReadBE(index, 4, 4) != index.size()) {
        return false;
    }
    const std::size_t count = ItemRightsReadBE(index, 12, 2);
    if (count == 0) {
        return true;
    }
    const std::size_t headers = ItemRightsReadBE(index, 8, 4);
    if (ItemRightsReadBE(index, 14, 2) != 20 || headers > index.size() ||
        count > (index.size() - headers) / 20) {
        return false;
    }
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t header = headers + 20 * i;
        if (ItemRightsReadBE(index, header + 16, 2) != type) {
            continue;
        }
        const std::size_t data_offset = ItemRightsReadBE(index, header, 4);
        const u32 total = ItemRightsReadBE(index, header + 4, 4);
        const std::size_t entry_size = ItemRightsReadBE(index, header + 8, 4);
        const std::size_t section_size = ItemRightsReadBE(index, header + 12, 4);
        if (ItemRightsReadBE(index, header + 18, 2) & 0x100 ||
            entry_size != ITEM_RIGHTS_INPUT_SIZES[type] || data_offset > index.size() ||
            section_size > index.size() - data_offset || total > section_size / entry_size) {
            return false;
        }
        result.total = total;
        if (offset >= total) {
            return true;
        }
        result.written = std::min<u32>(total - offset, static_cast<u32>(buffer_size / output_size));
        result.records.resize(static_cast<std::size_t>(result.written) * output_size);
        for (u32 j = 0; j < result.written; ++j) {
            const auto input = index.subspan(
                data_offset + (static_cast<std::size_t>(offset) + j) * entry_size, entry_size);
            auto output = std::span<u8>(result.records).subspan(j * output_size, output_size);
            switch (type) {
            case 1:
                std::copy_n(input.begin(), 16, output.begin());
                ItemRightsWriteLE(output, 16, ItemRightsReadBE(input, 16, 4), 4);
                break;
            case 2:
            case 6:
                ItemRightsWriteLE(output, 0, ItemRightsReadBE(input, 0, 4), 4);
                std::copy_n(input.begin() + 4, 16, output.begin() + 4);
                ItemRightsWriteLE(output, 20, ItemRightsReadBE(input, 20, 4), 4);
                break;
            case 3:
                ItemRightsWriteLE(output, 0, ItemRightsReadBE(input, 0, 4), 2);
                std::copy_n(input.begin() + 4, 128, output.begin() + 2);
                break;
            case 4:
                ItemRightsWriteLE(output, 0, ItemRightsReadBE(input, 0, 2), 2);
                ItemRightsWriteLE(output, 4, ItemRightsReadBE(input, 2, 2), 4);
                ItemRightsWriteLE(output, 8, ItemRightsReadBE(input, 4, 4), 4);
                break;
            case 5:
                for (std::size_t k = 0; k < 2; ++k) {
                    std::reverse_copy(input.begin() + 8 * k, input.begin() + 8 * (k + 1),
                                      output.begin() + 8 * k);
                }
                break;
            }
        }
        return true;
    }
    return true;
}

} // namespace Service::AM
