#include "FIRe/TextLayout.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <cstdlib>

#include "FIRe/DisplayList/TextField.h"
#include "FIRe/TextLines.h"
#include "FIRe/Movie.h"
#include "FIRe/Swf/EditText.h"
#include "Gear/Bytes.h"
#include "FIRe/Swf/Records.h"
#include "Resource/ResourceContainer.h"

// TextLayout (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   TextLayout.cpp                    (no class of its own)
//   TextBreak.cpp                     (no class of its own)
//   Font.cpp                          (no class of its own)

namespace LyN::FIRe {

namespace {

// The field's rectangle inset 40 twips (2 pixels) on every side (0xB13A80 -> 0xB04670(0x28)): the
// text's box
constexpr i32 kGutter = 40;

i32 twips(f32 px) { return i32(std::lround(px * 20.0f)); }

TextFormat defaultFormat(const TextField& field) {
    const EditTextDef& d = field.def();
    TextFormat f;
    if (const FontDef* font = field.movie().font(d.fontId)) f.font = font->name;
    f.size = d.height / 20.0f;
    f.color = d.color;
    f.align = d.align;
    f.leftMargin = d.leftMargin / 20.0f;
    f.rightMargin = d.rightMargin / 20.0f;
    f.indent = d.indent / 20.0f;
    f.leading = d.leading / 20.0f;

    return f;
}

// A script's format (TextField::Format) over a text format: the fields it sets
void applyFormat(TextFormat& f, const TextField::Format& o) {
    if (o.font) f.font = *o.font;
    if (o.size) f.size = *o.size;
    if (o.color) f.color = *o.color;
    if (o.bold) f.bold = *o.bold;
    if (o.italic) f.italic = *o.italic;
    if (o.underline) f.underline = *o.underline;
    if (o.align) f.align = *o.align;
    if (o.leading) f.leading = *o.leading;
    if (o.letterSpacing) f.letterSpacing = *o.letterSpacing;
    if (o.leftMargin) f.leftMargin = *o.leftMargin;
    if (o.rightMargin) f.rightMargin = *o.rightMargin;
    if (o.indent) f.indent = *o.indent;
}

// FIRe's 16.16 conversion of twips to quarter pixels, x 0x3333 (0xADC920): rounded to nearest
i32 quarterPixels(i32 twipsValue) { return i32((i64(twipsValue) * 0x3333 + 0x8000) >> 16); }

// The box the text lays out in: the field's rectangle inset (0xB13A80)
TextBox boxOf(const Rect& rect, bool wordWrap, bool password, bool complexBreaks) {
    TextBox box;
    box.left = rect.xMin + kGutter;
    box.right = rect.xMax - kGutter;
    box.top = rect.yMin + kGutter;
    box.bottom = rect.yMax - kGutter;
    box.wordWrap = wordWrap;
    box.password = password;
    box.complexBreaks = complexBreaks;

    return box;
}

// The glyph's quad in quarter pixels (0xC3DD70) from the pen (x, y) in quarter pixels: the .ffd
// record's box x the scale; with a clip (the field's x bounds, 0xC3E180 passes them -4 and +4) the
// quad cut at both sides and its texture coordinates with it
void addQuad(TextLayout& out, const TextChar& c, i32 penX, i32 penY, f32 scale, bool clip, f32 clipMin, f32 clipMax) {
    const Glyph& g = *c.glyph;
    f32 x0 = f32(g.x) * scale + f32(penX);
    const f32 width = f32(g.w) * scale;
    f32 x1 = x0 + width;
    const f32 y0 = f32(penY) + scale * f32(g.y);
    const f32 y1 = y0 + f32(g.h) * scale;
    f32 u0 = g.u0, v0 = g.v0, u1 = g.u1, v1 = g.v1;

    if (clip) {
        f32 cutLeft = 0, cutRight = 0;
        if (x0 < clipMin) {
            cutLeft = clipMin - x0;
            x0 = clipMin;
        }

        if (x1 < clipMin) x1 = clipMin;
        if (clipMax < x1) {
            cutRight = x1 - clipMax;
            x1 = clipMax;
        }

        if (clipMax < x0) x0 = clipMax;
        if (cutLeft > 0) {
            if (u0 <= u1)
                u0 = u0 + ((u1 - u0) * cutLeft) / width;
            else
                v0 = v0 + (cutLeft * (v1 - v0)) / width;
        }

        if (cutRight > 0) {
            if (u0 <= u1)
                u1 = u1 - ((u1 - u0) * cutRight) / width;
            else
                v1 = v1 - ((v1 - v0) * cutRight) / width;
        }
    }

    GlyphQuad q;
    q.font = c.font;
    q.page = g.page;
    q.x0 = x0 * 5.0f;  // quarter pixels to twips
    q.y0 = y0 * 5.0f;
    q.x1 = x1 * 5.0f;
    q.y1 = y1 * 5.0f;
    q.u0 = u0;
    q.v0 = v0;
    q.u1 = u1;
    q.v1 = v1;
    q.rotated = g.rotated();

    // the format's colour, opaque (its record's +0x78 with A = 255)
    q.color = Rgba{c.format->color.r, c.format->color.g, c.format->color.b, 255};
    out.quads.push_back(q);
}

}  // namespace

TextLayout layoutText(const TextField& field, const FontLookup& fonts) {
    TextLayout out;
    const EditTextDef& def = field.def();
    TextFormat base = defaultFormat(field);

    applyFormat(base, field.newFormat());  // the default for the text (setNewTextFormat, textColor)
    std::vector<TextParagraph> paragraphs = field.html()
                                                ? parseHtmlText(field.text(), base,
                                                                [&](const std::string& selector, TextFormat& format) {
                                                                    const auto found = field.styles().find(selector);
                                                                    if (found == field.styles().end()) return;
                                                                    const auto& style = found->second;
                                                                    if (style.font) format.font = *style.font;
                                                                    if (style.size) format.size = *style.size;
                                                                    if (style.color) format.color = *style.color;
                                                                    if (style.bold) format.bold = *style.bold;
                                                                    if (style.italic) format.italic = *style.italic;
                                                                    if (style.underline)
                                                                        format.underline = *style.underline;
                                                                    if (style.align) format.align = *style.align;
                                                                    if (style.leading) format.leading = *style.leading;
                                                                    if (style.letterSpacing)
                                                                        format.letterSpacing = *style.letterSpacing;
                                                                    if (style.leftMargin)
                                                                        format.leftMargin = *style.leftMargin;
                                                                    if (style.rightMargin)
                                                                        format.rightMargin = *style.rightMargin;
                                                                    if (style.indent) format.indent = *style.indent;
                                                                })
                                                : plainText(field.text(), base);

    for (TextParagraph& p : paragraphs) {  // over the text there is (setTextFormat, textColor)
        applyFormat(p.format, field.currentFormat());
        for (TextRun& r : p.runs) applyFormat(r.format, field.currentFormat());
    }

    const bool password = def.has(EditTextDef::kPassword);
    const bool wordWrap = field.wordWrap();
    const bool readOnly = def.has(EditTextDef::kReadOnly);

    // 0xB17D10: whether the field's font names a language (byte 3 of its DefineFont3)
    const Font* fieldFont = fonts(base.font, def.fontId);
    const bool complexBreaks = fieldFont && fieldFont->language() != 0;

    // the characters of each paragraph, a '\r' ending all but the last (the exe's one record of
    // 6-byte characters holds the paragraph marks) [I: the mark takes the format of the text before it]
    std::vector<TextLine> lines;
    for (size_t pi = 0; pi < paragraphs.size(); pi++) {
        const TextParagraph& p = paragraphs[pi];
        TextLine line;
        line.paragraph = &p.format;
        auto add = [&](char32_t code, const TextFormat& format) {
            TextChar c;
            c.code = code;
            c.format = &format;
            c.font = fonts(format.font, def.fontId);
            c.sizeTw = twips(format.size);
            c.spacingTw = twips(format.letterSpacing);
            c.glyph = c.font ? c.font->glyph(password ? U'*' : code) : nullptr;
            if (c.glyph) c.advance = ((i32(u16(c.glyph->advance)) * c.sizeTw) >> 10) / 20;
            line.chars.push_back(c);
        };

        const TextFormat* last = &p.format;
        for (const TextRun& r : p.runs) {
            for (const char32_t code : r.text) add(code, r.format);
            last = &r.format;
        }

        if (pi + 1 < paragraphs.size()) add(U'\r', *last);
        lines.push_back(std::move(line));
    }

    if (lines.empty()) {
        TextLine line;
        line.paragraph = &base;
        lines.push_back(std::move(line));
    }

    Rect rect = field.bounds();
    TextBox box = boxOf(rect, wordWrap, password, complexBreaks);
    breakLines(lines, box);

    // a line without characters is as tall as the field's default format (0xB12270: +0xC0, +0xC4, +0xB8)
    LineMetrics empty;
    {
        const i32 size = twips(base.size);
        empty.ascent = formatAscent(fieldFont, size);
        empty.descent = formatDescent(fieldFont, size);
        empty.leading = twips(base.leading);
    }

    std::vector<LineMetrics> metrics;
    for (const TextLine& l : lines) metrics.push_back(lineMetrics(l, empty));

    // textWidth: the widest line without its start or alignment (0xB13490); textHeight: the lines'
    // heights less the last one's leading (0xB13370), a last line with no characters not counted in
    // a read-only field
    i32 textWidth = 0;
    for (size_t i = 0; i < lines.size(); i++) {
        const PlacedLine placed = placeLine(lines[i], i ? &lines[i - 1] : nullptr, box);
        textWidth = std::max(textWidth, placed.end - placed.start);
    }

    size_t counted = lines.size();
    if (readOnly && counted && lines[counted - 1].chars.empty()) counted--;
    i32 textHeight = 0;
    for (size_t i = 0; i < counted; i++) textHeight += metrics[i].total();
    if (counted > 1) textHeight -= metrics[counted - 1].leading;
    out.textWidth = textWidth / 20.0f;
    out.textHeight = textHeight / 20.0f;

    // autoSize (0xB17840): the rectangle takes the text's size and a gutter of 40 twips each side,
    // the width about the edge or centre it keeps, the height down from the top
    if (field.autoSize() != TextField::kNone) {
        if (!wordWrap) {
            const i32 w = textWidth + 2 * kGutter;
            if (field.autoSize() == TextField::kLeft) {
                rect.xMax = rect.xMin + w;
            } else if (field.autoSize() == TextField::kCenter) {
                const i32 mid = (rect.xMax + rect.xMin) / 2;
                rect.xMin = mid - w / 2;
                rect.xMax = w / 2 + mid;
            } else {
                rect.xMin = rect.xMax - w;
            }
        }

        rect.yMax = rect.yMin + textHeight + 2 * kGutter;
        box = boxOf(rect, wordWrap, password, complexBreaks);
    }

    out.bounds = rect;

    // the quads (0xB15280, 0xB4FC20): line by line down from the box's top while they fit (a line
    // whose bottom, less its leading, passes the box's bottom isn't drawn unless it is the first),
    // each run's glyphs from the run's start. A pen is in whole quarter pixels (x rounded to a
    // multiple of 4: a pixel); a glyph's top is its baseline less the format's ascent.
    // The clip to the box's x bounds +-1 pixel is on when the text overflows a field that doesn't
    // wrap [V 0xB15280 -> 0xB12590] (or its font isn't outlines)
    const bool clip = !def.has(EditTextDef::kUseOutlines) || (!wordWrap && textWidth > box.width());
    const f32 clipMin = f32(quarterPixels(box.left) - 4), clipMax = f32(quarterPixels(box.right) + 4);
    i32 accumulated = 0;

    for (size_t li = 0; li < lines.size(); li++) {
        const TextLine& line = lines[li];
        const LineMetrics& m = metrics[li];
        const i32 top = box.top + accumulated, bottom = top + m.total();

        if (li > 0 && box.height() + box.top < bottom - m.leading) break;
        const PlacedLine placed = placeLine(line, li ? &lines[li - 1] : nullptr, box);
        const i32 baseline = top + m.ascent;
        for (const LineRun& run : placed.runs) {
            if (run.tab) continue;
            if (run.count == 1 && line.chars[run.first].code == 10) continue;  // (0xB4FC20: a lone newline)
            i32 advanced = 0;
            for (size_t k = 0; k < run.count; k++) {
                const TextChar& c = line.chars[run.first + k];
                if (!c.glyph) continue;  // takes no room
                if (c.code != 0x20 && c.code != 0xa0 && c.glyph->w > 0 && c.glyph->h > 0) {
                    const i32 penX = ((quarterPixels(box.left + run.x + advanced) + 2) >> 2) << 2;
                    const i32 penY = quarterPixels(baseline - formatAscent(c.font, c.sizeTw));
                    const f32 scale = f32(c.sizeTw) * 4.0f / f32(c.font->atlasEm20());

                    addQuad(out, c, penX, penY, scale, clip, clipMin, clipMax);
                }

                i32 advance = c.advance;
                if (k != run.count - 1) advance += c.spacingTw;
                advanced += advance & 0xffff;
            }
        }

        accumulated += m.total();
        if (box.height() < accumulated) break;
    }

    return out;
}

namespace {

// The exe's tables (0xD0A540.. and 0xD0A708..), sorted lists of UTF-16 code units the breaker
// binary-searches (0xB507F0). 0xD0A540 and 0xD0A708 hold the same 44 codes, 0xD0A688 / 0xD0A868 and
// 0xD0A6D0 / 0xD0A8B0 the same 35 and 28; 0xD0A598 has 119 codes and 0xD0A760 the same with ten
// zeros after them, which the search of 129 entries reads
// clang-format off
constexpr u16 kNoLineEnd[] = {  // 0xD0A708: no line may end after these (opening brackets, signs)
    40, 91, 123, 160, 3852, 3898, 3900, 5787, 8199, 8209, 8218, 8222, 8239, 8261, 8317, 8333, 9001, 12296, 12298,
    12300, 12302, 12304, 12308, 12310, 12312, 12314, 12317, 64830, 65077, 65079, 65081, 65083, 65085, 65087,
    65089, 65091, 65113, 65115, 65117, 65279, 65288, 65339, 65371, 65378};
constexpr u16 kNoLineStart[] = {  // 0xD0A598 (0xD0A760): no line may start with these (closing brackets, marks)
    33, 41, 44, 46, 58, 59, 63, 93, 125, 160, 1417, 3674, 3675, 3852, 3899, 3901, 5788, 6100, 6102, 6103, 6104,
    6105, 6106, 8199, 8209, 8239, 8252, 8260, 8262, 8318, 8334, 9002, 12289, 12290, 12293, 12297, 12299, 12301,
    12303, 12305, 12309, 12311, 12313, 12315, 12316, 12318, 12319, 12353, 12355, 12357, 12359, 12361, 12387,
    12419, 12421, 12423, 12430, 12443, 12444, 12445, 12446, 12449, 12451, 12453, 12455, 12457, 12483, 12515,
    12517, 12519, 12526, 12533, 12534, 12539, 12541, 64831, 65078, 65080, 65082, 65084, 65086, 65088, 65090,
    65092, 65104, 65106, 65108, 65109, 65110, 65111, 65114, 65116, 65118, 65279, 65281, 65289, 65292, 65294,
    65306, 65307, 65311, 65341, 65373, 65377, 65379, 65380, 65381, 65383, 65384, 65385, 65386, 65387, 65388,
    65389, 65390, 65391, 65392, 65438, 65439, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
constexpr u16 kPrefixSigns[] = {  // 0xD0A868 (0xD0A688): signs that stay with the digits after them
    45, 36, 43, 92, 163, 164, 165, 177, 2546, 2547, 3647, 6107, 8352, 8353, 8354, 8355, 8356, 8357, 8358, 8360,
    8361, 8362, 8363, 8364, 8365, 8366, 8367, 8470, 8722, 8723, 65129, 65284, 65505, 65509, 65510};
constexpr u16 kSuffixSigns[] = {  // 0xD0A8B0 (0xD0A6D0): signs that stay with the digits before them
    37, 162, 176, 8240, 8241, 8242, 8243, 8244, 8245, 8246, 8247, 8359, 8451, 8457, 8486, 65130, 65285, 65504,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
// clang-format on

// 0xB507F0: a binary search of the first `count` entries (the exe's reads the table as it lies)
bool inTable(const u16* table, u32 count, u16 c) {
    int hi = int(count) - 1, lo = 0;
    while (lo <= hi) {
        const int mid = (hi + lo) >> 1;
        if (c == table[mid]) return true;
        if (c < table[mid])
            hi = mid - 1;
        else
            lo = mid + 1;
    }
    return false;
}

// 0xB028D0: Arabic, Syriac and Arabic presentation forms
bool isArabic(u16 c) {
    return (c >= 0x600 && c <= 0x6ff) || (c >= 0x750 && c <= 0x77f) || (c >= 0xfb50 && c <= 0xfdff) ||
           (c >= 0xfe70 && c <= 0xfeff);
}

// 0xB02A10: not Arabic and not one of ! . ?
bool joinsBreak(u16 c) { return !isArabic(c) && c != 0x21 && c != 0x2e && c != 0x3f; }

// The breakers' "both are Latin, Greek, Cyrillic or Hebrew" tests: the first character below 0x500,
// in 0x530..(limit) or 0x1E00..0x22FF (wrapped as a 16-bit sum); the second below 0x500, in 0x530..(limit)
// or 0x1E00..0x22FF. `limit` is 0x700 in 0xB50840, 0x600 in 0xB509F0 and 0xB506E0
bool latinFirst(u16 c, u16 limit) { return c < 0x500 || (c > 0x52f && c < limit) || u16(c + 0xe200) < 0x500; }
bool latinSecond(u16 c, u16 limit) { return c < 0x500 || (c > 0x52f && c < limit) || (c > 0x1dff && c < 0x2300); }

bool isDigit(u16 c) { return u16(c - 0x30) < 10; }

// 0xB50970: the East Asian line breaking (kinsoku): no break after an opening bracket, before a
// closing mark, between a sign and its digits
bool eastAsianBreak(u16 c, u16 n) {
    if (inTable(kNoLineEnd, 0x2c, c)) return false;
    if (inTable(kNoLineStart, 0x77, n)) return false;
    if (isDigit(n) && inTable(kPrefixSigns, 0x23, c)) return false;
    if (isDigit(c) && inTable(kSuffixSigns, 0x1c, n)) return false;
    return true;
}

// 0xB506E0: a break between two characters outside the Latin range
bool otherScriptBreak(u16 c, u16 n) {
    if (latinFirst(c, 0x600) && latinSecond(n, 0x600)) return c == 0x20 || c == 0x2d || n == 0x20 || n == 0x2d;
    if (inTable(kNoLineEnd, 0x2c, c)) return false;
    if (inTable(kNoLineStart, 0x81, n)) return false;
    if (isDigit(n) && inTable(kPrefixSigns, 0x23, c)) return false;
    if (isDigit(c) && inTable(kSuffixSigns, 0x1c, n)) return false;
    return true;
}

}  // namespace

bool breakFirstSearch(char32_t cc, char32_t nn) {
    const u16 c = u16(cc), n = u16(nn);
    if (latinFirst(c, 0x700) && latinSecond(n, 0x700)) return c == 0x2d || c == 0x20 || n == 0x20 || c == 9 || n == 9;
    if (!isArabic(c) && !isArabic(n)) return eastAsianBreak(c, n);
    return joinsBreak(c) || joinsBreak(n);
}

bool breakBetween(char32_t cc, char32_t nn, bool complex) {
    const u16 c = u16(cc), n = u16(nn);
    if (!complex) return c == 0x20 || c == 0x2d;
    if (latinFirst(c, 0x600) && latinSecond(n, 0x600)) return c == 0x20 || c == 0x2d || n == 0x20;
    if (!isArabic(c) && !isArabic(n)) return otherScriptBreak(c, n);
    return joinsBreak(c) || joinsBreak(n);
}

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
