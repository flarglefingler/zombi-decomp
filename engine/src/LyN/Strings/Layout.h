#pragma once

#include <span>
#include <vector>

#include "Strings/StringSystem.h"

// STR text layout: the entry's markup and font sources in, positioned glyph quads out (what the render pass draws).
// In the order of the header: GlyphQuad (one quad), TextLayout (the quads and the text's size), layout().
// Was: Layout.h (unchanged in the merge: only named and formatted).
// Specified in docs/formats/fire.md (the STR text module).

namespace LyN::Strings {

// The CPU half of 0x516350 -> 0x516AB0 -> 0x48E770. Coordinates are pixels in
// the STR viewport, with its origin at the upper left. UVs retain the TEX/FOD
// orientation; the render pass samples that texture with the PC's UVs.
struct GlyphQuad {
    static constexpr u32 kOpaqueWhite = 0xffffffff;  // ARGB: alpha in the top byte

    // The rectangle, in viewport pixels
    f32 x = 0;
    f32 y = 0;
    f32 width = 0;
    f32 height = 0;

    // The glyph's UVs in its font page (the FOD record)
    f32 u0 = 0;
    f32 u1 = 0;
    f32 v0 = 0;
    f32 v1 = 0;
    u32 color = kOpaqueWhite;
    u32 textureKey = 0;
    f32 colorMul[4] = {1, 1, 1, 1};
    u16 character = 0;
};

struct TextLayout {
    std::vector<GlyphQuad> glyphs;
    f32 width = 0;
    f32 height = 0;
};

// The entry's markup and font sources, in pixels at the current viewport size.
// This does not mutate the store; STR keeps strings between frames.
TextLayout layout(const Entry& entry, std::span<const std::optional<GlyphSource>> sources, u32 viewportWidth,
                  u32 viewportHeight);

}  // namespace LyN::Strings
