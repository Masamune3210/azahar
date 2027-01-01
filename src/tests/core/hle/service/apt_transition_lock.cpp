// Copyright 2027 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <catch2/catch_test_macros.hpp>
#include "core/hle/service/apt/transition_lock.h"

TEST_CASE("APT transition lock respects masks and forced acquisition", "[core][apt]") {
    Service::APT::TransitionLock lock;

    REQUIRE(lock.TryAcquire(0x0001));
    CHECK_FALSE(lock.TryAcquire(0x0002));
    REQUIRE(lock.TryAcquire(0x0003));
    REQUIRE(lock.TryAcquire(0x0002));
    lock.Release(0x0004);
    CHECK_FALSE(lock.TryAcquire(0x0004));
    lock.Release(0x0002);
    REQUIRE(lock.TryAcquire(0x0004));
    lock.ForceAcquire(0x0020);
    CHECK_FALSE(lock.TryAcquire(0x0004));
    REQUIRE(lock.TryAcquire(0x0020));
    lock.Release(0);
    REQUIRE(lock.TryAcquire(0));
    REQUIRE(lock.TryAcquire(0x0080));
    CHECK_FALSE(lock.TryAcquire(0));
}
