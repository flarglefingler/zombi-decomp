// STR text layout: turns an entry's markup string and its font sources into positioned glyph quads for the renderer.
// In the order of the file: the constants, the small parsers of the markup's arguments (decimal, hex and fractional
// numbers: 0x517BC0, 0x518610, 0x518400), the alignment helpers, then layout() (the slash commands 0x516350 reads,
// the line breaks, the box and background, and the alignment 0x516AB0 applies).
// Was: Layout.h, Layout.cpp (one pair, not merged: only named and formatted).
// Specified in docs/formats/fire.md (the STR text module) and the addresses cited below.
#include "Strings/Layout.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace LyN::Strings {
namespace {

// The markup's number bases (0x517BC0, 0x518610, 0x518400)
constexpr i32 kDecimalBase = 10;
constexpr i32 kHexBase = 16;
constexpr i32 kHexLetterValue = 10;      // 'a' and 'A' are 10 in a hex number
constexpr f32 kDecimalPlaceStep = 0.1f;  // each digit after the point is a tenth of the one before

// The fixed sizes of the original's text path
constexpr f32 kReferenceWidth = 640.0f;                   // 0x4AA9A0 +0x50/+0x54: the font sources' 640-wide screen
constexpr size_t kMaxPlacedGlyphs = 4096;                 // 0x48DBE0's descriptor capacity
constexpr i32 kLastGlyphCodeOfLayout = i32(kGlyphCodeCount) - 1;  // FOD has precisely 256 records (0x54EFF0)
constexpr size_t kQuotedSymbolLength = 3;                 // /Fd/ bgs='x': the quote, the character, the quote

// The colour the text starts with: white, fully opaque (a quad's colour is ARGB, alpha in the top byte)
constexpr u32 kDefaultTextRgb = 0xffffff;
constexpr u32 kDefaultTextAlpha = 0xff;
constexpr u32 kRgbMask = 0xffffff;                   // /C/ and /c/ keep the low 24 bits
constexpr u32 kAlphaMask = 0xff;                     // /A/ and /a/ keep the low 8 bits
constexpr u32 kAlphaShift = 24;                      // the alpha is the colour's top byte
constexpr u32 kDefaultBackgroundColor = 0xffffffff;  // /Fd/ bgc: opaque white until the markup sets it

// The /J/ and /j/ alignment codes (the values 0x516AB0 reads: 1 and 2; [I] 3, justified, is stored and never read)
constexpr u8 kAlignHorizontalCentre = 1;   // x: c
constexpr u8 kAlignHorizontalRight = 2;    // x: r
constexpr u8 kAlignHorizontalJustify = 3;  // x: j
constexpr u8 kAlignVerticalCentre = 1;     // y: c
constexpr u8 kAlignVerticalBottom = 2;     // y: b

u32 decimal(std::u16string_view text) {  // 0x517BC0: stop at its first non-digit
    u32 value = 0;
    for (char16_t character : text) {
        if (character < u'0' || character > u'9') break;
        value = value * kDecimalBase + u32(character - u'0');
    }

    return value;
}

u32 hex(std::u16string_view text) {  // 0x518610
    u32 value = 0;
    for (char16_t character : text) {
        if (character >= u'0' && character <= u'9')
            value = value * kHexBase + u32(character - u'0');
        else if (character >= u'a' && character <= u'f')
            value = value * kHexBase + u32(character - u'a' + kHexLetterValue);
        else if (character >= u'A' && character <= u'F')
            value = value * kHexBase + u32(character - u'A' + kHexLetterValue);
        else
            break;
    }

    return value;
}

f32 number(std::u16string_view text) {  // 0x518400: decimal digits with one fractional point
    f32 value = 0, place = 0;
    for (char16_t character : text) {
        if (character == u'.' && place == 0) {
            place = kDecimalPlaceStep;
            continue;
        }

        if (character < u'0' || character > u'9') break;
        if (place == 0) {
            value = value * kDecimalBase + f32(character - u'0');
        } else {
            value += f32(character - u'0') * place;
            place *= kDecimalPlaceStep;
        }
    }

    return value;
}

// 0x516AB0: how far left of its anchor a line of this width starts
f32 horizontalOffset(u8 alignment, f32 width) {
    // (a nested ternary kept: an if chain compiles to other instructions)
    return alignment == kAlignHorizontalCentre ? width * 0.5f : alignment == kAlignHorizontalRight ? width : 0;
}

// 0x516AB0: how far the whole text's top moves from its anchor
f32 verticalOffset(u8 alignment, f32 height) {
    // (a nested ternary kept: an if chain compiles to other instructions)
    return alignment == kAlignVerticalCentre ? -height * 0.5f : alignment == kAlignVerticalBottom ? -height : 0;
}

struct PositionedGlyph {
    GlyphQuad quad;
    u32 line = 0;
    bool space = false;
};

}  // namespace

// One long function (about 190 lines), kept whole. Cutting out the /Fd/ background settings (the one clean seam) made
// the compiler inline `hex` and the parsers into the cut piece and changed the function's code; the other steps (the
// slash commands, the box and background, the alignment) share a dozen locals that the lambdas below capture, and the
// float code of the widths and offsets must keep one shape.
TextLayout layout(const Entry& entry, std::span<const std::optional<GlyphSource>> sources, u32 viewportWidth,
                  u32 viewportHeight) {
    TextLayout out;

    // An entry in use (flag 2) is laid out, and so is the one whose time ran out in this frame's count
    // (flag 8: 0x4AAF70 frees the slot, 0x4AA9A0 draws it once more): the menu pointer and the minimap's
    // dots, submitted afresh each frame with a time of at most one frame, are drawn only in that frame
    if (!(entry.displayed || entry.expiring) || sources.empty() || !viewportWidth || !viewportHeight) return out;

    std::vector<PositionedGlyph> placed;
    std::vector<f32> lineWidths(1, 0);
    f32 penX = 0;
    f32 penY = 0;
    f32 lineHeight = 0;
    f32 permanentScale = 1;
    f32 nextScale = 1;
    u32 permanentFont = 0;
    u32 nextFont = 0;
    u32 permanentColor = kDefaultTextRgb;
    u32 nextColor = permanentColor;
    u32 permanentAlpha = kDefaultTextAlpha;
    u32 nextAlpha = permanentAlpha;
    u8 alignX = 0;
    u8 alignY = 0;
    f32 boxWidth = 0;
    f32 boxHeight = 0;
    f32 backgroundMarginX = 0;
    f32 backgroundMarginY = 0;
    u32 backgroundColor = kDefaultBackgroundColor;
    u32 backgroundSymbol = 0;
    u32 backgroundFont = 0;
    u32 line = 0;
    const f32 sourceScale = f32(viewportWidth) / kReferenceWidth;  // 0x4AA9A0 +0x50/+0x54

    auto newLine = [&] {
        lineWidths[line] = std::max(lineWidths[line], penX);
        penY += lineHeight;
        lineHeight = 0;
        penX = 0;
        ++line;
        lineWidths.push_back(0);
    };

    // One character: a line break, or a glyph quad at the pen; then the one-shot font, scale, colour and alpha
    // fall back to the permanent ones
    auto draw = [&](char16_t character) {
        if (character == u'\n') {
            newLine();
            return;
        }

        if (nextFont >= sources.size() || !sources[nextFont]) return;
        const GlyphSource& font = *sources[nextFont];
        if (character > kLastGlyphCodeOfLayout) return;
        const auto& uv = font.uv[character];
        const f32 width = std::abs(uv[1] - uv[0]) * font.width * font.scaleX * nextScale * sourceScale;
        const f32 height = std::abs(uv[3] - uv[2]) * font.height * font.scaleY * nextScale * sourceScale;

        if (placed.size() < kMaxPlacedGlyphs) {
            GlyphQuad quad;
            quad.x = penX;
            quad.y = penY;
            quad.width = width;
            quad.height = height;
            quad.u0 = uv[0];
            quad.u1 = uv[1];
            quad.v0 = uv[2];
            quad.v1 = uv[3];
            quad.color = (nextAlpha << kAlphaShift) | nextColor;
            quad.textureKey = font.textureKey;
            std::copy(std::begin(font.colorMul), std::end(font.colorMul), std::begin(quad.colorMul));
            quad.character = character;
            placed.push_back({quad, line, character == u' '});
        }

        penX += width;
        lineHeight = std::max(lineHeight, height);
        nextScale = permanentScale;
        nextFont = permanentFont;
        nextColor = permanentColor;
        nextAlpha = permanentAlpha;
    };

    // The markup: plain characters are drawn; "/x.../" is a slash command, its letter and its argument up to the
    // closing slash
    for (size_t i = 0; i < entry.text.size();) {
        const char16_t character = entry.text[i];
        if (character != u'/' || i + 1 >= entry.text.size()) {
            draw(character);
            ++i;
            continue;
        }

        const size_t end = entry.text.find(u'/', i + 1);
        if (end == std::u16string::npos) break;
        const char16_t tag = entry.text[i + 1];
        const std::u16string_view arg(entry.text.data() + i + 2, end - i - 2);

        switch (tag) {  // 0x516350's slash commands
            case u'/':  // two slashes: a literal slash
                draw(u'/');
                break;
            case u'&':  // a character by its decimal code
                draw(char16_t(decimal(arg)));
                break;
            case u'n':  // a line break
                newLine();
                break;
            case u'F':  // the box (/Fw/ width, /Fh/ height, /Fs/ both), the background (/Fd/), or else the font
                if (!arg.empty() && arg[0] == u'w') {
                    boxWidth = number(arg.substr(1)) * viewportWidth;
                } else if (!arg.empty() && arg[0] == u'h') {
                    boxHeight = number(arg.substr(1)) * viewportHeight;
                } else if (!arg.empty() && arg[0] == u's') {
                    // 0x518500 accepts the first non-digit/non-dot as the separator,
                    // not specifically a comma.
                    const auto values = arg.substr(1);
                    const size_t separator = values.find_first_not_of(u"0123456789.");
                    boxWidth = number(values) * viewportWidth;
                    if (separator != std::u16string_view::npos)
                        boxHeight = number(values.substr(separator + 1)) * viewportHeight;
                } else if (!arg.empty() && arg[0] == u'd') {
                    // 0x517E90: /Fd key=value .../ sets the box margins, colour,
                    // symbol and source font. Uppercase X/Y are pixels; lowercase
                    // x/y are viewport fractions.
                    for (size_t at = 1; at < arg.size();) {
                        while (at < arg.size() && arg[at] == u' ') ++at;
                        const size_t stop = arg.find(u' ', at);
                        const auto item =
                            arg.substr(at, stop == std::u16string_view::npos ? arg.size() - at : stop - at);
                        const size_t eq = item.find(u'=');

                        if (eq != std::u16string_view::npos) {
                            const auto key = item.substr(0, eq);
                            const auto value = item.substr(eq + 1);
                            if (key == u"X") {
                                backgroundMarginX = f32(decimal(value));
                            } else if (key == u"x") {
                                backgroundMarginX = number(value) * viewportWidth;
                            } else if (key == u"Y") {
                                backgroundMarginY = f32(decimal(value));
                            } else if (key == u"y") {
                                backgroundMarginY = number(value) * viewportHeight;
                            } else if (key == u"bgc") {
                                backgroundColor = hex(value);
                            } else if (key == u"bgs") {
                                // a quoted character ('x') or a decimal code
                                backgroundSymbol =
                                    value.size() >= kQuotedSymbolLength && value.front() == u'\'' && value[2] == u'\''
                                        ? u32(value[1])
                                        : decimal(value);
                            } else if (key == u"bgf") {
                                backgroundFont = decimal(value);
                            }
                        }

                        if (stop == std::u16string_view::npos) break;
                        at = stop + 1;
                    }
                } else {
                    nextFont = permanentFont = decimal(arg);
                }

                break;
            case u'f':  // the next glyph's font
                nextFont = decimal(arg);
                break;
            case u'S':  // the scale, from now on
                nextScale = permanentScale = number(arg);
                break;
            case u's':  // the next glyph's scale
                nextScale = number(arg);
                break;
            case u'C':  // the colour (RGB, hex), from now on
                nextColor = permanentColor = hex(arg) & kRgbMask;
                break;
            case u'c':  // the next glyph's colour
                nextColor = hex(arg) & kRgbMask;

                break;
            case u'A':  // the alpha (hex), from now on
                nextAlpha = permanentAlpha = hex(arg) & kAlphaMask;
                break;
            case u'a':  // the next glyph's alpha
                nextAlpha = hex(arg) & kAlphaMask;
                break;
            case u'J':  // the alignment: "x" then c, r or j; "y" then c or b
            case u'j':
                for (size_t at = 0; at + 1 < arg.size(); ++at) {
                    // (nested ternaries kept: an if chain or a helper compiles to other instructions)
                    if (arg[at] == u'x')
                        alignX = arg[at + 1] == u'c'   ? kAlignHorizontalCentre
                                 : arg[at + 1] == u'r' ? kAlignHorizontalRight
                                 : arg[at + 1] == u'j' ? kAlignHorizontalJustify
                                                       : 0;
                    if (arg[at] == u'y')
                        alignY = arg[at + 1] == u'c'   ? kAlignVerticalCentre
                                 : arg[at + 1] == u'b' ? kAlignVerticalBottom
                                                       : 0;
                }

                break;
            default:
                break;  // 0x516350 skips unknown /.../ tags.
        }

        i = end + 1;
    }

    lineWidths[line] = std::max(lineWidths[line], penX);
    out.width = *std::max_element(lineWidths.begin(), lineWidths.end());
    out.height = penY + lineHeight;

    // 0x516AB0 aligns each line, then the text's full height. The script's
    // position is passed to 0x4AA9A0 as a viewport fraction.
    const f32 originX = entry.position[0] * viewportWidth;
    const f32 originY = entry.position[1] * viewportHeight;
    const f32 verticalShift = verticalOffset(alignY, out.height);

    if (backgroundSymbol && backgroundFont < sources.size() && sources[backgroundFont]) {
        // 0x516350 emits a type-2 descriptor with FOD UVs. 0x516AB0 turns
        // its unit rectangle into the text or /Fw/+/Fh/ box plus /Fd/ margins.
        const GlyphSource& font = *sources[backgroundFont];
        const auto& uv = font.uv[u8(backgroundSymbol)];
        const f32 width = boxWidth > 0 ? boxWidth : out.width;
        const f32 height = boxHeight > 0 ? boxHeight : out.height;
        GlyphQuad background;

        background.x = originX - horizontalOffset(alignX, out.width) - backgroundMarginX;
        background.y = originY + verticalShift - backgroundMarginY;
        background.width = width + 2 * backgroundMarginX;
        background.height = height + 2 * backgroundMarginY;
        background.u0 = uv[0];
        background.u1 = uv[1];
        background.v0 = uv[2];
        background.v1 = uv[3];
        background.color = backgroundColor;
        background.textureKey = font.textureKey;
        std::copy(std::begin(font.colorMul), std::end(font.colorMul), std::begin(background.colorMul));
        background.character = u16(backgroundSymbol);
        out.glyphs.push_back(background);
    }

    for (const PositionedGlyph& glyph : placed) {
        if (glyph.space) continue;  // 0x48E770 does not emit a visible space quad.
        GlyphQuad quad = glyph.quad;
        const f32 width = lineWidths[glyph.line];
        quad.x += originX - horizontalOffset(alignX, width);
        quad.y += originY + verticalShift;
        out.glyphs.push_back(quad);
    }

    return out;
}

}  // namespace LyN::Strings
