#pragma once

#include <map>
#include <memory>
#include <span>
#include <vector>

#include "Gear/Types.h"

// The mobile target's ASTC encoder (data-optimiser.md 7): Arm's astcenc, LDR profile, one context per block size and
// mode, made on first use and kept by the encoder (one encoder per worker thread). The normal-map mode takes X from R
// and Y from G and stores them as astcenc's normal layout (X in RGB, Y in alpha; ASTCENC_FLG_MAP_NORMAL).
// Built only when the build found astcenc (ZD_HAVE_ASTCENC); astcAvailable() says which.
// Ours.

namespace Host::DataPack {

bool astcAvailable();

class AstcEncoder {
public:
    explicit AstcEncoder(float quality);  // an astcenc effort, 0 (fastest) to 100 (exhaustive)
    ~AstcEncoder();
    AstcEncoder(const AstcEncoder&) = delete;
    AstcEncoder& operator=(const AstcEncoder&) = delete;

    // RGBA8 in, ASTC blocks out. Throws Gear::LoadError.
    std::vector<u8> encode(std::span<const u8> rgba, u32 width, u32 height, u32 blockSize, bool normalLayout);

    // ASTC blocks in, RGBA8 out (for the quality measurements). Throws Gear::LoadError.
    std::vector<u8> decode(std::span<const u8> blocks, u32 width, u32 height, u32 blockSize, bool normalLayout);

private:
    struct Context;
    Context& context(u32 blockSize, bool normalLayout);

    float quality_;
    std::map<u32, std::unique_ptr<Context>> contexts_;
};

}  // namespace Host::DataPack
