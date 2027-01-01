// Copyright 2027 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#pragma once

#include <boost/serialization/access.hpp>
#include "common/common_types.h"

namespace Service::APT {

class TransitionLock {
public:
    bool TryAcquire(u16 mask) {
        if (held_mask == 0) {
            held_mask = mask;
            return true;
        }
        if ((held_mask & mask) == 0) {
            return false;
        }
        held_mask |= mask;
        return true;
    }

    void ForceAcquire(u16 mask) {
        held_mask = mask;
    }

    void Release(u16 mask) {
        if (mask == 0 || (held_mask & mask) != 0) {
            held_mask = 0;
        }
    }

private:
    u16 held_mask{};

    template <class Archive>
    void serialize(Archive& ar, const unsigned int) {
        ar & held_mask;
    }
    friend class boost::serialization::access;
};

} // namespace Service::APT
