#pragma once

#include <functional>
#include <string>
#include <vector>

#include "FIRe/Swf/Records.h"

// A text field's text laid out into glyph quads from its fonts' .ffd atlases (docs/formats/fire.md
// 4): FIRe draws text as textured quads cut from the atlas pages, not as the glyphs' outlines.
namespace LyN::FIRe {

class Font;
class TextField;

struct GlyphQuad {
    const Font* font = nullptr;
    u8 page = 0;

    // The quad in the field's coordinates (twips), top-left to bottom-right
    f32 x0 = 0, y0 = 0, x1 = 0, y1 = 0;

    // The atlas rectangle as Glyph has it: (u0, v0) at the quad's top-left, (u1, v1) at its
    // bottom-right; turned glyphs (u1 < u0) map their u along the quad's y
    f32 u0 = 0, v0 = 0, u1 = 0, v1 = 0;
    bool rotated = false;
    Rgba color;
};

struct TextLayout {
    std::vector<GlyphQuad> quads;
    f32 textWidth = 0, textHeight = 0;  // pixels, as TextField.textWidth / textHeight
    Rect bounds;                        // the field's (twips), an auto-sized one's fitted to its text
};

// The font for a text format's face: the movie's font tag of that name (or the field's own font),
// its .ffd for the language. nullptr: the text isn't drawn.
using FontLookup = std::function<const Font*(const std::string& face, u16 fieldFontId)>;

TextLayout layoutText(const TextField& field, const FontLookup& fonts);

}  // namespace LyN::FIRe
