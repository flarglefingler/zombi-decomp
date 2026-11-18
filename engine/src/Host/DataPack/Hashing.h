#pragma once

#include <array>
#include <span>
#include <string>

#include "Gear/Types.h"

// The two hashes of the data pack (docs/after-finishing/data-optimiser.md 5.4):
//   Sha256  the identity of a file's original bytes (what verify compares). Incremental; on Apple systems it runs on
//           CommonCrypto, elsewhere on the portable implementation (sha256Portable), which the tests check against it.
//   xxh64   the check of one stored chunk (XXH64, seed 0), read on every chunk the reader or verify decodes.
// Ours: the pack format has no counterpart in the original.

namespace Host::DataPack {

using Digest = std::array<u8, 32>;

class Sha256 {
public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;

    void update(std::span<const u8> bytes);
    Digest finish();

private:
    struct State;
    State* state_;
};

Digest sha256(std::span<const u8> bytes);
Digest sha256Portable(std::span<const u8> bytes);  // the portable path, whatever the platform
std::string hexDigest(const Digest& digest);

u64 xxh64(std::span<const u8> bytes, u64 seed = 0);

}  // namespace Host::DataPack
