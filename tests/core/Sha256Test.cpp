#include "Lyric/core/Sha256.hpp"
#include <gtest/gtest.h>

using lyric::core::Sha256;
using lyric::core::sha256Hex;

TEST(Sha256Test, EmptyInput) {
    EXPECT_EQ(sha256Hex("", 0), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
}

TEST(Sha256Test, KnownVectorAbc) {
    const std::string input = "abc";
    EXPECT_EQ(sha256Hex(input.data(), input.size()),
              "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST(Sha256Test, KnownVectorTwoBlockMessage) {
    // Standard FIPS 180-2 multi-block test vector - exercises the padding
    // path that spills into a second 64-byte block, not just the simple
    // single-block case above.
    const std::string input = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    EXPECT_EQ(sha256Hex(input.data(), input.size()),
              "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
}

TEST(Sha256Test, IncrementalUpdateMatchesOneShot) {
    const std::string input = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";

    Sha256 incremental;
    incremental.update(input.data(), 10);
    incremental.update(input.data() + 10, input.size() - 10);

    EXPECT_EQ(incremental.finalizeHex(), sha256Hex(input.data(), input.size()));
}

TEST(Sha256Test, DifferentInputsProduceDifferentHashes) {
    EXPECT_NE(sha256Hex("abc", 3), sha256Hex("abd", 3));
}
