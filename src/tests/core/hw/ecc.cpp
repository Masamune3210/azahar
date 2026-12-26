// Copyright 2026 Azahar Emulator Project
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <catch2/catch_test_macros.hpp>
#include "core/hw/ecc.h"

TEST_CASE("ECC maps zero coordinates to the point at infinity", "[core][hw][ecc]") {
    const HW::ECC::PublicKey identity{};
    CHECK(identity.AsCryptoPPPoint().identity);

    // A nonzero coordinate must not be mistaken for the identity.
    HW::ECC::PublicKey nonzero{};
    nonzero.xy.back() = 1;
    CHECK_FALSE(nonzero.AsCryptoPPPoint().identity);

    const auto [private_key, public_key] = HW::ECC::GenerateKeyPair();
    CHECK_FALSE(public_key.AsCryptoPPPoint().identity);
    CHECK(HW::ECC::MakePublicKey(private_key).xy == public_key.xy);
}

TEST_CASE("ECC agreement rejects the point at infinity", "[core][hw][ecc]") {
    const auto private_key = HW::ECC::GenerateKeyPair().first;
    const HW::ECC::PublicKey identity{};

    // This should return a failure even in Crypto++ debug builds.
    CHECK(HW::ECC::Agree(private_key, identity).empty());
}

TEST_CASE("Process9 ticket agreement encodes the identity coordinate", "[core][hw][ecc]") {
    const auto private_key_a = HW::ECC::GenerateKeyPair().first;
    const auto private_key_b = HW::ECC::GenerateKeyPair().first;
    const HW::ECC::PublicKey identity{};
    const std::vector<u8> expected(HW::ECC::INT_SIZE);

    CHECK(HW::ECC::AgreeProcess9Ticket(private_key_a, identity) == expected);
    CHECK(HW::ECC::AgreeProcess9Ticket(private_key_b, identity) == expected);
    CHECK(HW::ECC::Agree(private_key_a, identity).empty());
}

TEST_CASE("Process9 ticket agreement preserves regular ECC agreement", "[core][hw][ecc]") {
    const auto private_key = HW::ECC::GenerateKeyPair().first;
    const auto public_key = HW::ECC::GenerateKeyPair().second;
    const auto expected = HW::ECC::Agree(private_key, public_key);
    REQUIRE_FALSE(expected.empty());
    CHECK(HW::ECC::AgreeProcess9Ticket(private_key, public_key) == expected);
}

TEST_CASE("ECC verification rejects the point at infinity", "[core][hw][ecc]") {
    const auto [private_key, public_key] = HW::ECC::GenerateKeyPair();
    const std::array<u8, 3> message{1, 2, 3};
    const auto signature = HW::ECC::Sign(message, private_key);
    CHECK(HW::ECC::Verify(message, signature, public_key));
    CHECK_FALSE(HW::ECC::Verify(message, signature, HW::ECC::PublicKey{}));
}

TEST_CASE("ECC agreement succeeds for valid key pairs", "[core][hw][ecc]") {
    const auto [private_key_a, public_key_a] = HW::ECC::GenerateKeyPair();
    const auto [private_key_b, public_key_b] = HW::ECC::GenerateKeyPair();

    const auto agreement_a = HW::ECC::Agree(private_key_a, public_key_b);
    const auto agreement_b = HW::ECC::Agree(private_key_b, public_key_a);
    REQUIRE_FALSE(agreement_a.empty());
    CHECK(agreement_a == agreement_b);
}
