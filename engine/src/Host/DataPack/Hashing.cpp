#include "DataPack/Hashing.h"

#include <cstring>

#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#endif

// SHA-256 (FIPS 180-4) and XXH64 (Yann Collet's xxHash, 64-bit variant), written from their published specifications.

namespace Host::DataPack {

namespace {

// The portable SHA-256: the 64 round constants and the compression function of FIPS 180-4, 6.2.
constexpr u32 kRoundConstants[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

constexpr u32 kInitialHash[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};

constexpr size_t kBlockBytes = 64;

u32 rotateRight(u32 value, int count) { return (value >> count) | (value << (32 - count)); }

struct PortableSha256 {
    u32 hash[8];
    u8 block[kBlockBytes];
    size_t blockUsed = 0;
    u64 totalBytes = 0;

    PortableSha256() { std::memcpy(hash, kInitialHash, sizeof hash); }

    void compress(const u8* data) {
        u32 schedule[64];
        for (int i = 0; i < 16; i++) {
            schedule[i] =
                u32(data[i * 4]) << 24 | u32(data[i * 4 + 1]) << 16 | u32(data[i * 4 + 2]) << 8 | u32(data[i * 4 + 3]);
        }

        for (int i = 16; i < 64; i++) {
            const u32 sigma0 =
                rotateRight(schedule[i - 15], 7) ^ rotateRight(schedule[i - 15], 18) ^ (schedule[i - 15] >> 3);
            const u32 sigma1 =
                rotateRight(schedule[i - 2], 17) ^ rotateRight(schedule[i - 2], 19) ^ (schedule[i - 2] >> 10);
            schedule[i] = schedule[i - 16] + sigma0 + schedule[i - 7] + sigma1;
        }

        u32 a = hash[0], b = hash[1], c = hash[2], d = hash[3], e = hash[4], f = hash[5], g = hash[6], h = hash[7];
        for (int i = 0; i < 64; i++) {
            const u32 sum1 = rotateRight(e, 6) ^ rotateRight(e, 11) ^ rotateRight(e, 25);
            const u32 choose = (e & f) ^ (~e & g);
            const u32 temp1 = h + sum1 + choose + kRoundConstants[i] + schedule[i];
            const u32 sum0 = rotateRight(a, 2) ^ rotateRight(a, 13) ^ rotateRight(a, 22);
            const u32 majority = (a & b) ^ (a & c) ^ (b & c);
            const u32 temp2 = sum0 + majority;
            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        hash[0] += a;
        hash[1] += b;
        hash[2] += c;
        hash[3] += d;
        hash[4] += e;
        hash[5] += f;
        hash[6] += g;
        hash[7] += h;
    }

    void update(const u8* data, size_t size) {
        totalBytes += size;
        while (size > 0) {
            if (blockUsed == 0 && size >= kBlockBytes) {
                compress(data);
                data += kBlockBytes;
                size -= kBlockBytes;
                continue;
            }

            const size_t take = std::min(size, kBlockBytes - blockUsed);
            std::memcpy(block + blockUsed, data, take);
            blockUsed += take;
            data += take;
            size -= take;
            if (blockUsed == kBlockBytes) {
                compress(block);
                blockUsed = 0;
            }
        }
    }

    Digest finish() {
        // The padding: 0x80, zeros up to 56 bytes into a block, then the message length in bits, big-endian
        const u64 bitLength = totalBytes * 8;
        const u8 one = 0x80;
        const u8 zero = 0;
        update(&one, 1);
        while (blockUsed != 56) update(&zero, 1);

        u8 length[8];
        for (int i = 0; i < 8; i++) length[i] = u8(bitLength >> (56 - 8 * i));
        update(length, 8);

        Digest digest;
        for (int i = 0; i < 8; i++) {
            digest[i * 4] = u8(hash[i] >> 24);
            digest[i * 4 + 1] = u8(hash[i] >> 16);
            digest[i * 4 + 2] = u8(hash[i] >> 8);
            digest[i * 4 + 3] = u8(hash[i]);
        }

        return digest;
    }
};

// XXH64's five primes and its round (xxHash specification, "XXH64 algorithm description")
constexpr u64 kPrime1 = 0x9E3779B185EBCA87ull;
constexpr u64 kPrime2 = 0xC2B2AE3D27D4EB4Full;
constexpr u64 kPrime3 = 0x165667B19E3779F9ull;
constexpr u64 kPrime4 = 0x85EBCA77C2B2AE63ull;
constexpr u64 kPrime5 = 0x27D4EB2F165667C5ull;

u64 rotateLeft64(u64 value, int count) { return (value << count) | (value >> (64 - count)); }

u64 xxhRound(u64 accumulator, u64 lane) {
    accumulator += lane * kPrime2;
    accumulator = rotateLeft64(accumulator, 31);
    return accumulator * kPrime1;
}

u64 xxhMerge(u64 hash, u64 accumulator) {
    hash ^= xxhRound(0, accumulator);
    return hash * kPrime1 + kPrime4;
}

}  // namespace

#ifdef __APPLE__
struct Sha256::State {
    CC_SHA256_CTX context;
};

Sha256::Sha256() : state_(new State) { CC_SHA256_Init(&state_->context); }

void Sha256::update(std::span<const u8> bytes) {
    // CC_LONG is 32-bit: feed large inputs in pieces
    constexpr size_t kPiece = size_t(1) << 30;
    for (size_t done = 0; done < bytes.size(); done += kPiece) {
        const size_t take = std::min(kPiece, bytes.size() - done);
        CC_SHA256_Update(&state_->context, bytes.data() + done, CC_LONG(take));
    }
}

Digest Sha256::finish() {
    Digest digest;
    CC_SHA256_Final(digest.data(), &state_->context);
    return digest;
}
#else
struct Sha256::State {
    PortableSha256 portable;
};

Sha256::Sha256() : state_(new State) {}

void Sha256::update(std::span<const u8> bytes) { state_->portable.update(bytes.data(), bytes.size()); }

Digest Sha256::finish() { return state_->portable.finish(); }
#endif

Sha256::~Sha256() { delete state_; }

Digest sha256(std::span<const u8> bytes) {
    Sha256 hasher;
    hasher.update(bytes);
    return hasher.finish();
}

Digest sha256Portable(std::span<const u8> bytes) {
    PortableSha256 hasher;
    hasher.update(bytes.data(), bytes.size());
    return hasher.finish();
}

std::string hexDigest(const Digest& digest) {
    static const char kHexDigits[] = "0123456789abcdef";
    std::string text;
    text.reserve(64);
    for (u8 byte : digest) {
        text += kHexDigits[byte >> 4];
        text += kHexDigits[byte & 15];
    }

    return text;
}

u64 xxh64(std::span<const u8> bytes, u64 seed) {
    const u8* data = bytes.data();
    const u8* const end = data + bytes.size();
    u64 hash;

    if (bytes.size() >= 32) {
        u64 lane1 = seed + kPrime1 + kPrime2;
        u64 lane2 = seed + kPrime2;
        u64 lane3 = seed;
        u64 lane4 = seed - kPrime1;
        while (data + 32 <= end) {
            lane1 = xxhRound(lane1, Gear::readU64(data));
            lane2 = xxhRound(lane2, Gear::readU64(data + 8));
            lane3 = xxhRound(lane3, Gear::readU64(data + 16));
            lane4 = xxhRound(lane4, Gear::readU64(data + 24));
            data += 32;
        }

        hash = rotateLeft64(lane1, 1) + rotateLeft64(lane2, 7) + rotateLeft64(lane3, 12) + rotateLeft64(lane4, 18);
        hash = xxhMerge(hash, lane1);
        hash = xxhMerge(hash, lane2);
        hash = xxhMerge(hash, lane3);
        hash = xxhMerge(hash, lane4);
    } else {
        hash = seed + kPrime5;
    }

    hash += u64(bytes.size());

    while (data + 8 <= end) {
        hash ^= xxhRound(0, Gear::readU64(data));
        hash = rotateLeft64(hash, 27) * kPrime1 + kPrime4;
        data += 8;
    }

    if (data + 4 <= end) {
        hash ^= u64(Gear::readU32(data)) * kPrime1;
        hash = rotateLeft64(hash, 23) * kPrime2 + kPrime3;
        data += 4;
    }

    while (data < end) {
        hash ^= u64(*data) * kPrime5;
        hash = rotateLeft64(hash, 11) * kPrime1;
        data++;
    }

    // The avalanche
    hash ^= hash >> 33;
    hash *= kPrime2;
    hash ^= hash >> 29;
    hash *= kPrime3;
    hash ^= hash >> 32;
    return hash;
}

}  // namespace Host::DataPack
