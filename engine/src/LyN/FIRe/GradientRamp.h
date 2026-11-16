#pragma once

#include <vector>

#include "Gear/Core/Types.h"

// The image FIRe's resource host makes of a gradient (docs/formats/fire.md 8.9): the stops of a
// DefineShape gradient fill (up to 16: a ratio byte and an RGBA colour each) and its kind become a
// texture the fill samples as it draws (0xB3C4B0). The kind is linear (0), radial (1) or focal (2);
// the spread and interpolation modes of the SWF are not read and the focal point is skipped
// (0xAE7770), so a focal gradient is a radial one.
namespace LyN::FIRe {

struct GradientKey {
    u8 ratio[16] = {};
    u8 rgba[16][4] = {};  // R, G, B, A as the stops give them
    u8 count = 0;
    u8 mode = 0;  // 0 linear, 1 radial, 2 focal
};

struct GradientRamp {
    u64 id = 0;  // a hash of the key: what a renderer caches the texture by
    u32 width = 0, height = 0;

    // A8R8G8B8 (0xAB51D0 asks 0xB48650 for its format 1): a texel's dword is alpha << 24 | red <<
    // 16 | green << 8 | blue. Left at the texture's initial colour (0xFF0000FF as the device stores
    // it, red) where 0xAB51D0 refuses the size.
    std::vector<u32> pixels;
    bool refused = false;
};

// FNV-1a over the key's stops, count and kind
u64 gradientKeyHash(const GradientKey& key);

// 0xAB52A0: the size of the texture. A linear ramp is a row, as wide as the finest colour step
// asks (a power of two, 2048 over the smallest ratio step, and at least 16 a stop); a radial one
// is a square of twice that width. At most 1024.
void gradientRampSize(const GradientKey& key, u32& width, u32& height);

// 0xAB51D0 (the checks) -> 0xB48650 (the colours): the ramp of a key. `format` is the texel layout
// 0xB48650 takes (0 RGBA, 1 ARGB as the game's textures, 2 ABGR); the host asks for 1.
GradientRamp makeGradientRamp(const GradientKey& key, u32 format = 1);

}  // namespace LyN::FIRe
