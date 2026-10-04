#include "Lyric/core/Sha256.hpp"

#include <algorithm>
#include <cstring>

namespace lyric::core {

namespace {

constexpr std::array<uint32_t, 64> kK = {
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2,
};

constexpr std::array<uint32_t, 8> kInitialState = {
    0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
    0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19,
};

uint32_t rotr(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32 - n));
}

} // namespace

Sha256::Sha256() : state_(kInitialState) {}

void Sha256::update(const void* data, std::size_t length) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    totalLength_ += length;

    while (length > 0) {
        const std::size_t spaceInBuffer = 64 - bufferLength_;
        const std::size_t toCopy = std::min(spaceInBuffer, length);
        std::memcpy(buffer_.data() + bufferLength_, bytes, toCopy);

        bufferLength_ += toCopy;
        bytes += toCopy;
        length -= toCopy;

        if (bufferLength_ == 64) {
            processBlock(buffer_.data());
            bufferLength_ = 0;
        }
    }
}

void Sha256::processBlock(const uint8_t* block) {
    std::array<uint32_t, 64> w{};
    for (int i = 0; i < 16; ++i) {
        w[static_cast<std::size_t>(i)] =
            (static_cast<uint32_t>(block[i * 4]) << 24) |
            (static_cast<uint32_t>(block[i * 4 + 1]) << 16) |
            (static_cast<uint32_t>(block[i * 4 + 2]) << 8) |
            (static_cast<uint32_t>(block[i * 4 + 3]));
    }
    for (int i = 16; i < 64; ++i) {
        const uint32_t s0 = rotr(w[static_cast<std::size_t>(i - 15)], 7) ^
                             rotr(w[static_cast<std::size_t>(i - 15)], 18) ^
                             (w[static_cast<std::size_t>(i - 15)] >> 3);
        const uint32_t s1 = rotr(w[static_cast<std::size_t>(i - 2)], 17) ^
                             rotr(w[static_cast<std::size_t>(i - 2)], 19) ^
                             (w[static_cast<std::size_t>(i - 2)] >> 10);
        w[static_cast<std::size_t>(i)] = w[static_cast<std::size_t>(i - 16)] + s0 +
                                          w[static_cast<std::size_t>(i - 7)] + s1;
    }

    uint32_t a = state_[0], b = state_[1], c = state_[2], d = state_[3];
    uint32_t e = state_[4], f = state_[5], g = state_[6], h = state_[7];

    for (int i = 0; i < 64; ++i) {
        const uint32_t S1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        const uint32_t ch = (e & f) ^ (~e & g);
        const uint32_t temp1 = h + S1 + ch + kK[static_cast<std::size_t>(i)] + w[static_cast<std::size_t>(i)];
        const uint32_t S0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        const uint32_t temp2 = S0 + maj;

        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }

    state_[0] += a; state_[1] += b; state_[2] += c; state_[3] += d;
    state_[4] += e; state_[5] += f; state_[6] += g; state_[7] += h;
}

std::string Sha256::finalizeHex() {
    uint8_t padByte = 0x80;
    const uint64_t bitLength = totalLength_ * 8; // captured BEFORE padding is added

    update(&padByte, 1);

    uint8_t zero = 0;
    while (bufferLength_ != 56) {
        update(&zero, 1);
    }

    uint8_t lengthBytes[8];
    for (int i = 0; i < 8; ++i) {
        lengthBytes[i] = static_cast<uint8_t>(bitLength >> (56 - i * 8));
    }
    std::memcpy(buffer_.data() + bufferLength_, lengthBytes, 8);
    processBlock(buffer_.data());

    std::string hex;
    hex.reserve(64);
    static const char* kHexDigits = "0123456789abcdef";
    for (uint32_t word : state_) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            const uint8_t byte = static_cast<uint8_t>(word >> shift);
            hex.push_back(kHexDigits[byte >> 4]);
            hex.push_back(kHexDigits[byte & 0x0F]);
        }
    }
    return hex;
}

std::string sha256Hex(const void* data, std::size_t length) {
    Sha256 hasher;
    hasher.update(data, length);
    return hasher.finalizeHex();
}

} // namespace lyric::core
