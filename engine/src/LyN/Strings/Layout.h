#pragma once

#include <span>
#include <vector>

#include "Strings/StringSystem.h"

namespace LyN::Strings {

// The CPU half of 0x516350 -> 0x516AB0 -> 0x48E770. Coordinates are pixels in
// the STR viewport, with its origin at the upper left. UVs retain the TEX/FOD
// orientation; the render pass samples that texture with the PC's UVs.
struct GlyphQuad {
    f32 x = 0, y = 0, width = 0, height = 0;
    f32 u0 = 0, u1 = 0, v0 = 0, v1 = 0;
    u32 color = 0xffffffff;
    u32 textureKey = 0;
    f32 colorMul[4] = {1, 1, 1, 1};
    u16 character = 0;
};

struct TextLayout {
    std::vector<GlyphQuad> glyphs;
    f32 width = 0, height = 0;
};

// The entry's markup and font sources, in pixels at the current viewport size.
// This does not mutate the store; STR keeps strings between frames.
TextLayout layout(const Entry& entry, std::span<const std::optional<GlyphSource>> sources, u32 viewportWidth,
                  u32 viewportHeight);

}  // namespace LyN::Strings
