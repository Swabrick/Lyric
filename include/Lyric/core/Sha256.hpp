#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace lyric::core {

/// A self-contained SHA-256 implementation (FIPS 180-4), used for Module
/// 2's track identity fingerprinting. NOT intended for anything security-
/// sensitive (passwords, signatures, etc.) - just a cheap, deterministic
/// way to recognize "this is probably the same audio file" even if it
/// gets renamed or moved.
class Sha256 {
public:
    Sha256();

    /// Feeds more data into the hash. Can be called multiple times before
    /// finalizeHex() to hash data incrementally (e.g. in chunks) without
    /// holding it all in memory at once.
    void update(const void* data, std::size_t length);

    /// Finishes the hash and returns it as a 64-character lowercase hex
    /// string. Calling update() after finalizeHex() is undefined -
    /// construct a new Sha256 instead.
    std::string finalizeHex();

private:
    void processBlock(const uint8_t* block);

    std::array<uint32_t, 8> state_;
    std::array<uint8_t, 64> buffer_{};
    std::size_t bufferLength_ = 0;
    uint64_t totalLength_ = 0;
};

/// Convenience one-shot helper: hashes `data`/`length` and returns the hex
/// digest directly.
std::string sha256Hex(const void* data, std::size_t length);

} // namespace lyric::core
