#pragma once

#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "Gear/Core/Types.h"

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
    f32 u0 = 0, v0 = 0, u1 = 0, v1 = 0;

    // Its pixels' place from the pen at the line's top, and their size, at the size the pages
    // were drawn at (Font::atlasEm20) (the record as the glyph quads read it, 0xC3E180)
    i16 x = 0, y = 0, w = 0, h = 0;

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
    u16 ascent_ = 0, descent_ = 0;
    i16 leading_ = 0;
    std::unordered_map<u64, i16> kerning_;
};

}  // namespace LyN::FIRe
