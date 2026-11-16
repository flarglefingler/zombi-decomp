#include "FIRe/Font.h"

#include <cstdlib>

#include "Gear/Core/Bytes.h"
#include "FIRe/Swf/Records.h"
#include "Resource/ResourceContainer.h"

namespace LyN::FIRe {

// The .ffd's layout [I: read off the data, every byte of the five fonts accounted for; the exe
// reads the DefineFont3 part through 0xAE1940]:
//   u8 9 [I], u16 960 [I: the atlas em x 20], u8 page count, u16 glyph count, u16 32,
//   32 bytes [I: a hash]
//   u32 size, the DefineFont3 payload
//   page count x the .tex key as a null-terminated hex string
//   glyph count x 27 bytes: u16 code, u8 page, f32 u0, v0, u1, v1, s16 x, y, w, h
//   u16 0
Font::Font(std::span<const u8> d) {
    TagReader r(d);
    r.u8_();  // 9
    atlasEm20_ = r.u16_();
    const u8 pageCount = r.u8_();
    const u16 glyphCount = r.u16_();
    const u16 hashSize = r.u16_();

    r.skip(hashSize);
    const u32 size = r.u32_();
    const size_t bodyStart = r.pos();
    r.skip(size);
    const std::span<const u8> body = d.subspan(bodyStart, size);

    // DefineFont3 (the SWF specification): the layout and the code table, the glyphs' shapes unused
    {
        TagReader b(body);
        b.u16_();  // font id
        flags_ = b.u8_();
        language_ = b.u8_();
        const u8 nameLength = b.u8_();
        for (u32 i = 0; i < nameLength; i++) {
            const char c = char(b.u8_());
            if (c) name_ += c;
        }

        const u16 n = b.u16_();
        const size_t table = b.pos();
        const bool wideOffsets = flags_ & 0x08, wideCodes = flags_ & 0x04;

        b.skip(size_t(n) * (wideOffsets ? 4 : 2));
        const u32 codeOffset = wideOffsets ? b.u32_() : b.u16_();
        b.seek(table + codeOffset);
        std::vector<u16> codes(n);
        for (u32 i = 0; i < n; i++) codes[i] = wideCodes ? b.u16_() : b.u8_();
        std::vector<i16> advances(n, 0);
        if (flags_ & 0x80) {  // HasLayout
            ascent_ = b.u16_();
            descent_ = b.u16_();
            leading_ = b.i16_();
            for (u32 i = 0; i < n; i++) advances[i] = b.i16_();
            BitReader bits(body, b.pos());
            for (u32 i = 0; i < n; i++) readRect(bits);  // the glyphs' bounds
            b.seek(bits.bytePos());
            const u16 kerningCount = b.u16_();
            for (u32 i = 0; i < kerningCount; i++) {
                const u32 c1 = wideCodes ? b.u16_() : b.u8_();
                const u32 c2 = wideCodes ? b.u16_() : b.u8_();
                kerning_[u64(c1) << 32 | c2] = b.i16_();
            }
        }

        std::unordered_map<u32, i16> advanceOf;
        for (u32 i = 0; i < n; i++) advanceOf[codes[i]] = advances[i];

        for (u32 i = 0; i < pageCount; i++) pages_.push_back(u32(std::strtoul(r.cstr().c_str(), nullptr, 16)));
        for (u32 i = 0; i < glyphCount; i++) {
            Glyph g;
            g.code = r.u16_();
            g.page = r.u8_();
            g.u0 = r.f32_();
            g.v0 = r.f32_();
            g.u1 = r.f32_();
            g.v1 = r.f32_();
            g.x = r.i16_();
            g.y = r.i16_();
            g.w = r.i16_();
            g.h = r.i16_();
            if (auto it = advanceOf.find(g.code); it != advanceOf.end()) g.advance = it->second;
            byCode_[g.code] = u32(glyphs_.size());
            glyphs_.push_back(g);
        }
    }

    if (r.u16_() != 0 || !r.atEnd()) throw Gear::LoadError("fire: .ffd doesn't end where expected");
}

std::unique_ptr<Font> Font::fromResource(const LyN::Resource::Resource& resource) {
    resource.expectTag("FFD_");
    return std::make_unique<Font>(resource.data());
}

const Glyph* Font::glyph(u32 code) const {
    auto it = byCode_.find(code);
    return it == byCode_.end() ? nullptr : &glyphs_[it->second];
}

i32 Font::kerning(u32 left, u32 right) const {
    auto it = kerning_.find(u64(left) << 32 | right);
    return it == kerning_.end() ? 0 : it->second;
}

}  // namespace LyN::FIRe
