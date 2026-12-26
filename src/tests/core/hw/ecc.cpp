// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <catch2/catch_test_macros.hpp>
#include "core/hw/ecc.h"

TEST_CASE("ECC agreement reports invalid public keys", "[core][hw][ecc]") {
#ifdef CRYPTOPP_DEBUG
    SKIP("Crypto++ asserts on invalid public points in debug builds");
#else
    const auto private_key = HW::ECC::GenerateKeyPair().first;
    const HW::ECC::PublicKey invalid_public_key{};

    CHECK(HW::ECC::Agree(private_key, invalid_public_key).empty());
#endif
}

TEST_CASE("ECC agreement succeeds for valid key pairs", "[core][hw][ecc]") {
    const auto [private_key_a, public_key_a] = HW::ECC::GenerateKeyPair();
    const auto [private_key_b, public_key_b] = HW::ECC::GenerateKeyPair();

    const auto agreement_a = HW::ECC::Agree(private_key_a, public_key_b);
    const auto agreement_b = HW::ECC::Agree(private_key_b, public_key_a);
    REQUIRE_FALSE(agreement_a.empty());
    CHECK(agreement_a == agreement_b);
}
