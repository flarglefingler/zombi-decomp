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

// TextLayout (source): a text field's text laid out as glyph quads (layoutText), the character-pair classes of the
// line breaker (breakFirstSearch, breakBetween) and the .ffd font reader (Font::Font and its lookups).
// Was: TextLayout.cpp (layoutText and its helpers) / TextBreak.cpp (the break classes and the exe's code tables) /
// Font.cpp (the .ffd reader).
// Specs: docs/formats/fire.md 4 (text, fonts, where a line may break), 2.2 (the .ffd fonts).

namespace LyN::FIRe {

namespace {

// The field's rectangle inset 40 twips (2 pixels) on every side (0xB13A80 -> 0xB04670(0x28)): the
// text's box
constexpr i32 kGutter = 40;

// The units of the layout: the text is measured in twips (1/20 of a pixel), the pens and the quads' first
// form are in quarter pixels
constexpr f32 kTwipsPerPixel = 20.0f;
constexpr i32 kTwipsPerPixelWhole = 20;     // the same, for the exe's integer divisions
constexpr f32 kQuarterPixelToTwips = 5.0f;  // 20 twips per pixel over 4 quarter pixels
constexpr f32 kQuarterPixelsPerPixel = 4.0f;

// A glyph's advance is DefineFont3's value (1/20 of the 1024 em) times the size, shifted by the 1024 em's 10 bits
constexpr i32 kEmShift = 10;

// The 16.16 conversion of twips to quarter pixels (0xADC920): the factor 0x3333 / 0x10000 (a fifth: a twip is
// 1/20 pixel, a quarter pixel 1/4), rounded to nearest
constexpr i64 kTwipsToQuarterPixels = 0x3333;
constexpr i64 kRoundHalf = 0x8000;
constexpr i32 kFixedPointShift = 16;

// A pen is in whole pixels: quarter pixels shifted by 2 (4 to a pixel)
constexpr i32 kQuarterPixelShift = 2;

// The clip to the box's x bounds is one pixel (4 quarter pixels) beyond each side (0xC3E180 passes -4 and +4)
constexpr i32 kClipMarginQuarterPixels = 4;

// A glyph's advance is kept to 16 bits when it moves the pen along the run
constexpr i32 kLowHalfMask = 0xffff;

// Character codes
constexpr i32 kTab = 9;
constexpr i32 kNewline = 10;
constexpr i32 kSpace = 0x20;
constexpr i32 kNoBreakSpace = 0xa0;
constexpr i32 kExclamationMark = 0x21;
constexpr i32 kHyphen = 0x2d;
constexpr i32 kFullStop = 0x2e;
constexpr i32 kQuestionMark = 0x3f;

// The glyph quads are opaque
constexpr u8 kOpaqueAlpha = 255;

i32 twips(f32 px) { return i32(std::lround(px * kTwipsPerPixel)); }

TextFormat defaultFormat(const TextField& field) {
    const EditTextDef& definition = field.def();
    TextFormat format;
    if (const FontDef* font = field.movie().font(definition.fontId)) format.font = font->name;
    format.size = definition.height / kTwipsPerPixel;
    format.color = definition.color;
    format.align = definition.align;
    format.leftMargin = definition.leftMargin / kTwipsPerPixel;
    format.rightMargin = definition.rightMargin / kTwipsPerPixel;
    format.indent = definition.indent / kTwipsPerPixel;
    format.leading = definition.leading / kTwipsPerPixel;

    return format;
}

// A script's format (TextField::Format) over a text format: the fields it sets
void applyFormat(TextFormat& format, const TextField::Format& overrides) {
    if (overrides.font) format.font = *overrides.font;
    if (overrides.size) format.size = *overrides.size;
    if (overrides.color) format.color = *overrides.color;
    if (overrides.bold) format.bold = *overrides.bold;
    if (overrides.italic) format.italic = *overrides.italic;
    if (overrides.underline) format.underline = *overrides.underline;
    if (overrides.align) format.align = *overrides.align;
    if (overrides.leading) format.leading = *overrides.leading;
    if (overrides.letterSpacing) format.letterSpacing = *overrides.letterSpacing;
    if (overrides.leftMargin) format.leftMargin = *overrides.leftMargin;
    if (overrides.rightMargin) format.rightMargin = *overrides.rightMargin;
    if (overrides.indent) format.indent = *overrides.indent;
}

// FIRe's 16.16 conversion of twips to quarter pixels, x 0x3333 (0xADC920): rounded to nearest
i32 quarterPixels(i32 twipsValue) {
    return i32((i64(twipsValue) * kTwipsToQuarterPixels + kRoundHalf) >> kFixedPointShift);
}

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
void addQuad(TextLayout& out, const TextChar& character, i32 penX, i32 penY, f32 scale, bool clip, f32 clipMin,
             f32 clipMax) {
    const Glyph& glyph = *character.glyph;
    f32 x0 = f32(glyph.x) * scale + f32(penX);
    const f32 width = f32(glyph.w) * scale;
    f32 x1 = x0 + width;
    const f32 y0 = f32(penY) + scale * f32(glyph.y);
    const f32 y1 = y0 + f32(glyph.h) * scale;
    f32 u0 = glyph.u0;
    f32 v0 = glyph.v0;
    f32 u1 = glyph.u1;
    f32 v1 = glyph.v1;

    if (clip) {
        f32 cutLeft = 0;
        f32 cutRight = 0;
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

    GlyphQuad quad;
    quad.font = character.font;
    quad.page = glyph.page;
    quad.x0 = x0 * kQuarterPixelToTwips;  // quarter pixels to twips
    quad.y0 = y0 * kQuarterPixelToTwips;
    quad.x1 = x1 * kQuarterPixelToTwips;
    quad.y1 = y1 * kQuarterPixelToTwips;
    quad.u0 = u0;
    quad.v0 = v0;
    quad.u1 = u1;
    quad.v1 = v1;
    quad.rotated = glyph.rotated();

    // the format's colour, opaque (its record's +0x78 with A = 255)
    quad.color = Rgba{character.format->color.r, character.format->color.g, character.format->color.b, kOpaqueAlpha};
    out.quads.push_back(quad);
}

}  // namespace

// One function of about 190 lines, left whole on purpose: its steps (the paragraphs, the lines, their metrics, the
// auto-size, the quads) were tried as functions of their own, and each cut makes the compiler allocate registers
// and outline the lambdas differently (asm compare: the function differs), which is not a pure rewrite.
TextLayout layoutText(const TextField& field, const FontLookup& fonts) {
    TextLayout out;
    const EditTextDef& def = field.def();
    TextFormat base = defaultFormat(field);

    applyFormat(base, field.newFormat());  // the default for the text (setNewTextFormat, textColor)

    // One ternary, not a helper function: the style lambda is only made for HTML text, and a function that returns
    // the paragraphs compiles to other instructions
    // (the lambda writes the style's fields out: calling applyFormat() there compiles to other instructions)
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

    for (TextParagraph& paragraph : paragraphs) {  // over the text there is (setTextFormat, textColor)
        applyFormat(paragraph.format, field.currentFormat());
        for (TextRun& run : paragraph.runs) applyFormat(run.format, field.currentFormat());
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
    for (size_t paragraphIndex = 0; paragraphIndex < paragraphs.size(); paragraphIndex++) {
        const TextParagraph& paragraph = paragraphs[paragraphIndex];
        TextLine line;
        line.paragraph = &paragraph.format;
        auto addCharacter = [&](char32_t code, const TextFormat& format) {
            TextChar character;
            character.code = code;
            character.format = &format;
            character.font = fonts(format.font, def.fontId);
            character.sizeTw = twips(format.size);
            character.spacingTw = twips(format.letterSpacing);
            character.glyph = character.font ? character.font->glyph(password ? U'*' : code) : nullptr;
            if (character.glyph) {
                character.advance =
                    ((i32(u16(character.glyph->advance)) * character.sizeTw) >> kEmShift) / kTwipsPerPixelWhole;
            }

            line.chars.push_back(character);
        };

        const TextFormat* lastFormat = &paragraph.format;
        for (const TextRun& run : paragraph.runs) {
            for (const char32_t code : run.text) addCharacter(code, run.format);
            lastFormat = &run.format;
        }

        if (paragraphIndex + 1 < paragraphs.size()) addCharacter(U'\r', *lastFormat);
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
    for (const TextLine& line : lines) metrics.push_back(lineMetrics(line, empty));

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
    out.textWidth = textWidth / kTwipsPerPixel;
    out.textHeight = textHeight / kTwipsPerPixel;

    // autoSize (0xB17840): the rectangle takes the text's size and a gutter of 40 twips each side,
    // the width about the edge or centre it keeps, the height down from the top
    if (field.autoSize() != TextField::kNone) {
        if (!wordWrap) {
            const i32 width = textWidth + 2 * kGutter;
            if (field.autoSize() == TextField::kLeft) {
                rect.xMax = rect.xMin + width;
            } else if (field.autoSize() == TextField::kCenter) {
                const i32 mid = (rect.xMax + rect.xMin) / 2;
                rect.xMin = mid - width / 2;
                rect.xMax = width / 2 + mid;
            } else {
                rect.xMin = rect.xMax - width;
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
    const f32 clipMin = f32(quarterPixels(box.left) - kClipMarginQuarterPixels);
    const f32 clipMax = f32(quarterPixels(box.right) + kClipMarginQuarterPixels);
    i32 accumulated = 0;

    for (size_t lineIndex = 0; lineIndex < lines.size(); lineIndex++) {
        const TextLine& line = lines[lineIndex];
        const LineMetrics& lineHeights = metrics[lineIndex];
        const i32 top = box.top + accumulated;
        const i32 bottom = top + lineHeights.total();

        if (lineIndex > 0 && box.height() + box.top < bottom - lineHeights.leading) break;
        const PlacedLine placed = placeLine(line, lineIndex ? &lines[lineIndex - 1] : nullptr, box);
        const i32 baseline = top + lineHeights.ascent;
        for (const LineRun& run : placed.runs) {
            if (run.tab) continue;
            if (run.count == 1 && line.chars[run.first].code == kNewline) continue;  // (0xB4FC20: a lone newline)
            i32 advanced = 0;
            for (size_t k = 0; k < run.count; k++) {
                const TextChar& character = line.chars[run.first + k];
                if (!character.glyph) continue;  // takes no room
                if (character.code != kSpace && character.code != kNoBreakSpace && character.glyph->w > 0 &&
                    character.glyph->h > 0) {
                    // the pen in whole pixels: rounded to nearest (+ half a pixel, 2 quarter pixels)
                    const i32 penX = ((quarterPixels(box.left + run.x + advanced) + 2) >> kQuarterPixelShift)
                                     << kQuarterPixelShift;
                    const i32 penY = quarterPixels(baseline - formatAscent(character.font, character.sizeTw));
                    const f32 scale = f32(character.sizeTw) * kQuarterPixelsPerPixel / f32(character.font->atlasEm20());

                    addQuad(out, character, penX, penY, scale, clip, clipMin, clipMax);
                }

                i32 advance = character.advance;
                if (k != run.count - 1) advance += character.spacingTw;
                advanced += advance & kLowHalfMask;
            }
        }

        accumulated += lineHeights.total();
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

// How many entries of each table the breaker searches (see the note above: the exe's search reads the
// first 129 of the no-line-start list in 0xB506E0, its 119 codes in 0xB50970)
constexpr u32 kNoLineEndSearched = 0x2c;
constexpr u32 kNoLineStartSearched = 0x77;
constexpr u32 kNoLineStartSearchedPadded = 0x81;
constexpr u32 kPrefixSignsSearched = 0x23;
constexpr u32 kSuffixSignsSearched = 0x1c;

// The Arabic code ranges (0xB028D0): Arabic, the supplement, the two presentation forms
constexpr i32 kArabicFirst = 0x600;
constexpr i32 kArabicLast = 0x6ff;
constexpr i32 kArabicSupplementFirst = 0x750;
constexpr i32 kArabicSupplementLast = 0x77f;
constexpr i32 kArabicFormsAFirst = 0xfb50;
constexpr i32 kArabicFormsALast = 0xfdff;
constexpr i32 kArabicFormsBFirst = 0xfe70;
constexpr i32 kArabicFormsBLast = 0xfeff;

// The "Latin, Greek, Cyrillic or Hebrew" tests: below 0x500; from 0x530 up to a limit; and 0x1E00..0x22FF
constexpr i32 kLatinGreekCyrillicEnd = 0x500;
constexpr i32 kBeforeArmenian = 0x52f;  // the code below the first of 0x530..(limit)
constexpr i32 kBeforeLatinExtendedAdditional = 0x1dff;
constexpr i32 kLatinExtendedAdditionalEnd = 0x2300;
constexpr u16 kExtendedLatinWrap = 0xe200;  // 0x10000 - 0x1E00: the 16-bit sum that maps 0x1E00..0x22FF below 0x500

// The limit of the 0x530..(limit) range: 0xB50840 takes the larger one, 0xB509F0 and 0xB506E0 the smaller
constexpr u16 kFirstSearchLimit = 0x700;
constexpr u16 kLaterSearchLimit = 0x600;

constexpr u16 kDigitZero = 0x30;
constexpr u16 kDigitCount = 10;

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
    return (c >= kArabicFirst && c <= kArabicLast) || (c >= kArabicSupplementFirst && c <= kArabicSupplementLast) ||
           (c >= kArabicFormsAFirst && c <= kArabicFormsALast) || (c >= kArabicFormsBFirst && c <= kArabicFormsBLast);
}

// 0xB02A10: not Arabic and not one of ! . ?
bool joinsBreak(u16 c) { return !isArabic(c) && c != kExclamationMark && c != kFullStop && c != kQuestionMark; }

// The breakers' "both are Latin, Greek, Cyrillic or Hebrew" tests: the first character below 0x500,
// in 0x530..(limit) or 0x1E00..0x22FF (wrapped as a 16-bit sum); the second below 0x500, in 0x530..(limit)
// or 0x1E00..0x22FF. `limit` is 0x700 in 0xB50840, 0x600 in 0xB509F0 and 0xB506E0
bool latinFirst(u16 c, u16 limit) {
    return c < kLatinGreekCyrillicEnd || (c > kBeforeArmenian && c < limit) ||
           u16(c + kExtendedLatinWrap) < kLatinGreekCyrillicEnd;
}

bool latinSecond(u16 c, u16 limit) {
    return c < kLatinGreekCyrillicEnd || (c > kBeforeArmenian && c < limit) ||
           (c > kBeforeLatinExtendedAdditional && c < kLatinExtendedAdditionalEnd);
}

bool isDigit(u16 c) { return u16(c - kDigitZero) < kDigitCount; }

// 0xB50970: the East Asian line breaking (kinsoku): no break after an opening bracket, before a
// closing mark, between a sign and its digits
bool eastAsianBreak(u16 c, u16 n) {
    if (inTable(kNoLineEnd, kNoLineEndSearched, c)) return false;
    if (inTable(kNoLineStart, kNoLineStartSearched, n)) return false;
    if (isDigit(n) && inTable(kPrefixSigns, kPrefixSignsSearched, c)) return false;
    if (isDigit(c) && inTable(kSuffixSigns, kSuffixSignsSearched, n)) return false;

    return true;
}

// 0xB506E0: a break between two characters outside the Latin range
bool otherScriptBreak(u16 c, u16 n) {
    if (latinFirst(c, kLaterSearchLimit) && latinSecond(n, kLaterSearchLimit)) {
        return c == kSpace || c == kHyphen || n == kSpace || n == kHyphen;
    }

    if (inTable(kNoLineEnd, kNoLineEndSearched, c)) return false;
    if (inTable(kNoLineStart, kNoLineStartSearchedPadded, n)) return false;
    if (isDigit(n) && inTable(kPrefixSigns, kPrefixSignsSearched, c)) return false;
    if (isDigit(c) && inTable(kSuffixSigns, kSuffixSignsSearched, n)) return false;

    return true;
}

}  // namespace

bool breakFirstSearch(char32_t current, char32_t next) {
    const u16 c = u16(current);
    const u16 n = u16(next);
    if (latinFirst(c, kFirstSearchLimit) && latinSecond(n, kFirstSearchLimit)) {
        return c == kHyphen || c == kSpace || n == kSpace || c == kTab || n == kTab;
    }

    if (!isArabic(c) && !isArabic(n)) return eastAsianBreak(c, n);
    return joinsBreak(c) || joinsBreak(n);
}

bool breakBetween(char32_t current, char32_t next, bool complex) {
    const u16 c = u16(current);
    const u16 n = u16(next);
    if (!complex) return c == kSpace || c == kHyphen;
    if (latinFirst(c, kLaterSearchLimit) && latinSecond(n, kLaterSearchLimit)) {
        return c == kSpace || c == kHyphen || n == kSpace;
    }

    if (!isArabic(c) && !isArabic(n)) return otherScriptBreak(c, n);
    return joinsBreak(c) || joinsBreak(n);
}

namespace {

// DefineFont3's flags byte (the SWF specification)
constexpr i32 kFontWideOffsets = 0x08;  // 32-bit glyph offsets
constexpr i32 kFontWideCodes = 0x04;    // 16-bit codes
constexpr i32 kFontHasLayout = 0x80;    // ascent, descent, leading, advances, bounds and kerning follow

// The widths of DefineFont3's glyph offsets in bytes (the offset table is skipped over)
constexpr size_t kWideOffsetBytes = 4;
constexpr size_t kNarrowOffsetBytes = 2;

// A kerning pair's key: the left code in the high half
constexpr i32 kKerningLeftShift = 32;

constexpr int kHexRadix = 16;  // the pages' .tex keys are hex strings

}  // namespace

// The .ffd's layout [I: read off the data, every byte of the five fonts accounted for; the exe
// reads the DefineFont3 part through 0xAE1940]:
//   u8 9 [I], u16 960 [I: the atlas em x 20], u8 page count, u16 glyph count, u16 32,
//   32 bytes [I: a hash]
//   u32 size, the DefineFont3 payload
//   page count x the .tex key as a null-terminated hex string
//   glyph count x 27 bytes: u16 code, u8 page, f32 u0, v0, u1, v1, s16 x, y, w, h
//   u16 0
Font::Font(std::span<const u8> data) {
    TagReader reader(data);
    reader.u8_();  // 9
    atlasEm20_ = reader.u16_();
    const u8 pageCount = reader.u8_();
    const u16 glyphCount = reader.u16_();
    const u16 hashSize = reader.u16_();

    reader.skip(hashSize);
    const u32 size = reader.u32_();
    const size_t bodyStart = reader.pos();
    reader.skip(size);
    const std::span<const u8> body = data.subspan(bodyStart, size);

    // DefineFont3 (the SWF specification): the layout and the code table, the glyphs' shapes unused
    {
        TagReader bodyReader(body);
        bodyReader.u16_();  // font id
        flags_ = bodyReader.u8_();
        language_ = bodyReader.u8_();
        const u8 nameLength = bodyReader.u8_();
        for (u32 i = 0; i < nameLength; i++) {
            const char nameChar = char(bodyReader.u8_());
            if (nameChar) name_ += nameChar;
        }

        const u16 fontGlyphCount = bodyReader.u16_();
        const size_t offsetTable = bodyReader.pos();
        const bool wideOffsets = flags_ & kFontWideOffsets;
        const bool wideCodes = flags_ & kFontWideCodes;

        bodyReader.skip(size_t(fontGlyphCount) * (wideOffsets ? kWideOffsetBytes : kNarrowOffsetBytes));
        const u32 codeOffset = wideOffsets ? bodyReader.u32_() : bodyReader.u16_();
        bodyReader.seek(offsetTable + codeOffset);
        std::vector<u16> codes(fontGlyphCount);
        for (u32 i = 0; i < fontGlyphCount; i++) codes[i] = wideCodes ? bodyReader.u16_() : bodyReader.u8_();
        std::vector<i16> advances(fontGlyphCount, 0);
        if (flags_ & kFontHasLayout) {  // HasLayout
            ascent_ = bodyReader.u16_();
            descent_ = bodyReader.u16_();
            leading_ = bodyReader.i16_();
            for (u32 i = 0; i < fontGlyphCount; i++) advances[i] = bodyReader.i16_();
            BitReader bits(body, bodyReader.pos());
            for (u32 i = 0; i < fontGlyphCount; i++) readRect(bits);  // the glyphs' bounds
            bodyReader.seek(bits.bytePos());
            const u16 kerningCount = bodyReader.u16_();
            for (u32 i = 0; i < kerningCount; i++) {
                const u32 leftCode = wideCodes ? bodyReader.u16_() : bodyReader.u8_();
                const u32 rightCode = wideCodes ? bodyReader.u16_() : bodyReader.u8_();
                kerning_[u64(leftCode) << kKerningLeftShift | rightCode] = bodyReader.i16_();
            }
        }

        std::unordered_map<u32, i16> advanceOf;
        for (u32 i = 0; i < fontGlyphCount; i++) advanceOf[codes[i]] = advances[i];

        for (u32 i = 0; i < pageCount; i++) {
            pages_.push_back(u32(std::strtoul(reader.cstr().c_str(), nullptr, kHexRadix)));
        }

        for (u32 i = 0; i < glyphCount; i++) {
            Glyph glyph;
            glyph.code = reader.u16_();
            glyph.page = reader.u8_();
            glyph.u0 = reader.f32_();
            glyph.v0 = reader.f32_();
            glyph.u1 = reader.f32_();
            glyph.v1 = reader.f32_();
            glyph.x = reader.i16_();
            glyph.y = reader.i16_();
            glyph.w = reader.i16_();
            glyph.h = reader.i16_();
            if (auto it = advanceOf.find(glyph.code); it != advanceOf.end()) glyph.advance = it->second;
            byCode_[glyph.code] = u32(glyphs_.size());
            glyphs_.push_back(glyph);
        }
    }

    if (reader.u16_() != 0 || !reader.atEnd()) throw Gear::LoadError("fire: .ffd doesn't end where expected");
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
    auto it = kerning_.find(u64(left) << kKerningLeftShift | right);
    return it == kerning_.end() ? 0 : it->second;
}

}  // namespace LyN::FIRe
