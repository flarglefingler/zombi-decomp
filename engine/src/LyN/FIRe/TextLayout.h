#pragma once

#include <functional>
#include <string>
#include <vector>
#include <memory>
#include <span>
#include <unordered_map>

#include "FIRe/Swf/Records.h"
#include "Gear/Types.h"

// TextLayout (header): the text of a text field laid out as glyph quads cut from its fonts' atlases (GlyphQuad, the
// TextLayout result and layoutText), the line breaker's two character-pair tests (breakFirstSearch, breakBetween) and
// the .ffd fonts (Glyph, one glyph's atlas rectangle and metrics; Font, the .ffd reader and its lookups).
// Was: TextLayout.h (GlyphQuad, TextLayout, layoutText) / TextBreak.h (the break tests) / Font.h (Glyph, Font).
// Specs: docs/formats/fire.md 4 (text, fonts, where a line may break), 2.2 (the .ffd fonts).

namespace LyN::FIRe {

class Font;
class TextField;

// A text field's text laid out into glyph quads from its fonts' .ffd atlases (docs/formats/fire.md
// 4): FIRe draws text as textured quads cut from the atlas pages, not as the glyphs' outlines.
struct GlyphQuad {
    const Font* font = nullptr;
    u8 page = 0;

    // The quad in the field's coordinates (twips), top-left to bottom-right
    f32 x0 = 0;
    f32 y0 = 0;
    f32 x1 = 0;
    f32 y1 = 0;

    // The atlas rectangle as Glyph has it: (u0, v0) at the quad's top-left, (u1, v1) at its
    // bottom-right; turned glyphs (u1 < u0) map their u along the quad's y
    f32 u0 = 0;
    f32 v0 = 0;
    f32 u1 = 0;
    f32 v1 = 0;
    bool rotated = false;
    Rgba color;
};

struct TextLayout {
    std::vector<GlyphQuad> quads;
    // pixels, as TextField.textWidth / textHeight
    f32 textWidth = 0;
    f32 textHeight = 0;

    Rect bounds;  // the field's (twips), an auto-sized one's fitted to its text
};

// The font for a text format's face: the movie's font tag of that name (or the field's own font),
// its .ffd for the language. nullptr: the text isn't drawn.
using FontLookup = std::function<const Font*(const std::string& face, u16 fieldFontId)>;

TextLayout layoutText(const TextField& field, const FontLookup& fonts);

// Where FIRe may break a line of text (docs/formats/fire.md 4): the character-pair classes of the
// exe's line breaker, 0xB50840 (the first look for a break), 0xB509F0 (every later one), with the
// scripts' tests 0xB028D0, 0xB02A10, the East Asian rules 0xB506E0, 0xB50970 and their sorted
// tables (0xD0A540..0xD0A8B0, read off the exe).
// 0xB50840: whether a line may break between `c` and the character after it (0 at a line's end)
// for the first search, which also takes a tab as a break
bool breakFirstSearch(char32_t c, char32_t next);

// 0xB509F0: the same for every later search. `complex` is the language code of the field's font
// (0xB17D10: byte 3 of its DefineFont3, 0 = none) being nonzero: then a space after the pair
// also breaks it (a break before a space), and the East Asian and Arabic classes apply
bool breakBetween(char32_t c, char32_t next, bool complex);

}  // namespace LyN::FIRe

namespace LyN::Resource {
class Resource;
}

// FIRe's fonts (.ffd, tag FFD_, version 0; docs/formats/fire.md 2.2): a SWF DefineFont3 tag's
// payload, which the exe hands to its SWF font parser (0xAE1940 -> 0xAE4580, tag 0x4B), and the
// glyphs' places in BC4 atlas pages, the textures FIRe draws text from. Reader: tools/zombi/ffd.py.
namespace LyN::FIRe {

struct Glyph {
    u16 code = 0;
    u8 page = 0;

    // The glyph's rectangle in its page as the page reads flipped (the pages are stored bottom-up,
    // and the shader samples at 1 - v): (u0, v0) its top-left, (u1, v1) the opposite corner; a
    // glyph the packer turned 90 degrees has u1 < u0.
    f32 u0 = 0;
    f32 v0 = 0;
    f32 u1 = 0;
    f32 v1 = 0;

    // Its pixels' place from the pen at the line's top, and their size, at the size the pages
    // were drawn at (Font::atlasEm20) (the record as the glyph quads read it, 0xC3E180)
    i16 x = 0;
    i16 y = 0;
    i16 w = 0;
    i16 h = 0;

    // DefineFont3's layout (1/20 of the 1024 em)
    i16 advance = 0;

    bool rotated() const { return u1 < u0; }
};

class Font {
public:
    // Throws core::LoadError.
    explicit Font(std::span<const u8> data);
    static std::unique_ptr<Font> fromResource(const LyN::Resource::Resource& resource);

    const std::string& name() const { return name_; }

    // The em the atlas pages were drawn at, x 20: the header's u16 at 1 [I: 960, 48 pixels, in all
    // five fonts; the glyph quads scale by the text's size in twips over it, 0xC3E180, through the
    // font's vt+8, whose .ffd class isn't located]. FetteMitD's E then spans 555 / 1024 x 48 =
    // 26.0 pixels, its box's x 5 + w 21.
    u16 atlasEm20() const { return atlasEm20_; }
    u8 flags() const { return flags_; }  // DefineFont3's: 0x80 layout, 0x04 wide codes, ...
    u8 language() const { return language_; }  // DefineFont3's language code (0 none, 1 Latin, 2 Japanese, ...)
    const std::vector<u32>& pages() const { return pages_; }  // the atlas pages' .tex keys
    const Glyph* glyph(u32 code) const;

    // DefineFont3's layout, in 1/20 of the 1024 em
    u16 ascent() const { return ascent_; }
    u16 descent() const { return descent_; }
    i16 leading() const { return leading_; }
    i32 kerning(u32 left, u32 right) const;
    size_t glyphCount() const { return glyphs_.size(); }

private:
    std::string name_;
    u16 atlasEm20_ = 0;
    u8 flags_ = 0;
    u8 language_ = 0;
    std::vector<u32> pages_;
    std::vector<Glyph> glyphs_;
    std::unordered_map<u32, u32> byCode_;
    u16 ascent_ = 0;
    u16 descent_ = 0;
    i16 leading_ = 0;
    std::unordered_map<u64, i16> kerning_;
};

}  // namespace LyN::FIRe

namespace LyN::FIRe {}  // namespace LyN::FIRe
