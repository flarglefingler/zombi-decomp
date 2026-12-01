#pragma once

#include <string>

#include "Gear/Types.h"

// PixelDifference: how far two renders of the same pass are from each other, in 8-bit levels, the number the per-backend
// regress tolerance is chosen from (vulkan-backend.md 6). A pixel's difference is its largest channel difference; the
// regress script's own rule is "at most ZD_REGRESS_PIXELS (300) pixels differ by more than 2" (tools/regress.sh).

namespace Host::Render::Vulkan::Spike {

struct PixelDifference {
    u64 pixels = 0;
    u64 differing = 0;  // by at least 1 level
    u64 aboveOne = 0;  // by more than 1
    u64 aboveTwo = 0;  // by more than 2: what the regress script counts
    u32 maxLevel = 0;
    u32 firstX = 0, firstY = 0;  // the first pixel that differs
};

// Two BGRA8 images of the same size
PixelDifference comparePixels(const u8* a, const u8* b, u32 width, u32 height);

// Two RGBA16Float images (raw 16-bit patterns, non-negative values: the patterns order like the numbers): `aboveOne` counts
// the values more than one half-float step apart, `maxLevel` is the largest step difference
PixelDifference compareHalfPixels(const u8* a, const u8* b, u32 width, u32 height);

std::string describe(const PixelDifference& difference);

}  // namespace Host::Render::Vulkan::Spike
