#include "Strings/Layout.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace LyN::Strings {
namespace {

u32 decimal(std::u16string_view s) {  // 0x517BC0: stop at its first non-digit
    u32 n = 0;
    for (char16_t c : s) {
        if (c < u'0' || c > u'9') break;
        n = n * 10 + u32(c - u'0');
    }

    return n;
}

u32 hex(std::u16string_view s) {  // 0x518610
    u32 n = 0;
    for (char16_t c : s) {
        if (c >= u'0' && c <= u'9')
            n = n * 16 + u32(c - u'0');
        else if (c >= u'a' && c <= u'f')
            n = n * 16 + u32(c - u'a' + 10);
        else if (c >= u'A' && c <= u'F')
            n = n * 16 + u32(c - u'A' + 10);
        else
            break;
    }

    return n;
}

f32 number(std::u16string_view s) {  // 0x518400: decimal digits with one fractional point
    f32 n = 0, place = 0;
    for (char16_t c : s) {
        if (c == u'.' && place == 0) {
            place = 0.1f;
            continue;
        }

        if (c < u'0' || c > u'9') break;
        if (place == 0)
            n = n * 10 + f32(c - u'0');
        else {
            n += f32(c - u'0') * place;
            place *= 0.1f;
        }
    }

    return n;
}

struct PositionedGlyph {
    GlyphQuad quad;
    u32 line = 0;
    bool space = false;
};

}  // namespace

TextLayout layout(const Entry& entry, std::span<const std::optional<GlyphSource>> sources, u32 viewportWidth,
                  u32 viewportHeight) {
    TextLayout out;

    // An entry in use (flag 2) is laid out, and so is the one whose time ran out in this frame's count
    // (flag 8: 0x4AAF70 frees the slot, 0x4AA9A0 draws it once more): the menu pointer and the minimap's
    // dots, submitted afresh each frame with a time of at most one frame, are drawn only in that frame
    if (!(entry.displayed || entry.expiring) || sources.empty() || !viewportWidth || !viewportHeight) return out;
    std::vector<PositionedGlyph> placed;
    std::vector<f32> lineWidths(1, 0);
    f32 penX = 0, penY = 0, lineHeight = 0;
    f32 permanentScale = 1, nextScale = 1;
    u32 permanentFont = 0, nextFont = 0;
    u32 permanentColor = 0xffffff, nextColor = permanentColor;
    u32 permanentAlpha = 0xff, nextAlpha = permanentAlpha;
    u8 alignX = 0, alignY = 0;
    f32 boxWidth = 0, boxHeight = 0;
    f32 backgroundMarginX = 0, backgroundMarginY = 0;
    u32 backgroundColor = 0xffffffff, backgroundSymbol = 0, backgroundFont = 0;
    u32 line = 0;
    const f32 sourceScale = f32(viewportWidth) / 640.0f;  // 0x4AA9A0 +0x50/+0x54

    auto newLine = [&] {
        lineWidths[line] = std::max(lineWidths[line], penX);
        penY += lineHeight;
        lineHeight = 0;
        penX = 0;
        ++line;
        lineWidths.push_back(0);
    };

    auto draw = [&](char16_t c) {
        if (c == u'\n') {
            newLine();
            return;
        }

        if (nextFont >= sources.size() || !sources[nextFont]) return;
        const GlyphSource& font = *sources[nextFont];
        if (c > 255) return;  // FOD has precisely 256 records (0x54EFF0).
        const auto& uv = font.uv[c];
        const f32 width = std::abs(uv[1] - uv[0]) * font.width * font.scaleX * nextScale * sourceScale;
        const f32 height = std::abs(uv[3] - uv[2]) * font.height * font.scaleY * nextScale * sourceScale;

        if (placed.size() < 4096) {  // 0x48DBE0's descriptor capacity
            GlyphQuad q;
            q.x = penX;
            q.y = penY;
            q.width = width;
            q.height = height;
            q.u0 = uv[0];
            q.u1 = uv[1];
            q.v0 = uv[2];
            q.v1 = uv[3];
            q.color = (nextAlpha << 24) | nextColor;
            q.textureKey = font.textureKey;
            std::copy(std::begin(font.colorMul), std::end(font.colorMul), std::begin(q.colorMul));
            q.character = c;
            placed.push_back({q, line, c == u' '});
        }

        penX += width;
        lineHeight = std::max(lineHeight, height);
        nextScale = permanentScale;
        nextFont = permanentFont;
        nextColor = permanentColor;
        nextAlpha = permanentAlpha;
    };

    for (size_t i = 0; i < entry.text.size();) {
        const char16_t c = entry.text[i];
        if (c != u'/' || i + 1 >= entry.text.size()) {
            draw(c);
            ++i;
            continue;
        }

        const size_t end = entry.text.find(u'/', i + 1);
        if (end == std::u16string::npos) break;
        const char16_t tag = entry.text[i + 1];
        const std::u16string_view arg(entry.text.data() + i + 2, end - i - 2);

        switch (tag) {  // 0x516350's slash commands
            case u'/':
                draw(u'/');
                break;
            case u'&':
                draw(char16_t(decimal(arg)));
                break;
            case u'n':
                newLine();
                break;
            case u'F':
                if (!arg.empty() && arg[0] == u'w')
                    boxWidth = number(arg.substr(1)) * viewportWidth;
                else if (!arg.empty() && arg[0] == u'h')
                    boxHeight = number(arg.substr(1)) * viewportHeight;
                else if (!arg.empty() && arg[0] == u's') {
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
                            const auto key = item.substr(0, eq), value = item.substr(eq + 1);
                            if (key == u"X")
                                backgroundMarginX = f32(decimal(value));
                            else if (key == u"x")
                                backgroundMarginX = number(value) * viewportWidth;
                            else if (key == u"Y")
                                backgroundMarginY = f32(decimal(value));
                            else if (key == u"y")
                                backgroundMarginY = number(value) * viewportHeight;
                            else if (key == u"bgc")
                                backgroundColor = hex(value);
                            else if (key == u"bgs")
                                backgroundSymbol = value.size() >= 3 && value.front() == u'\'' && value[2] == u'\''
                                                       ? u32(value[1])
                                                       : decimal(value);
                            else if (key == u"bgf")
                                backgroundFont = decimal(value);
                        }

                        if (stop == std::u16string_view::npos) break;
                        at = stop + 1;
                    }
                } else
                    nextFont = permanentFont = decimal(arg);

                break;
            case u'f':
                nextFont = decimal(arg);
                break;
            case u'S':
                nextScale = permanentScale = number(arg);
                break;
            case u's':
                nextScale = number(arg);
                break;
            case u'C':
                nextColor = permanentColor = hex(arg) & 0xffffff;
                break;
            case u'c':
                nextColor = hex(arg) & 0xffffff;

                break;
            case u'A':
                nextAlpha = permanentAlpha = hex(arg) & 0xff;
                break;
            case u'a':
                nextAlpha = hex(arg) & 0xff;
                break;
            case u'J':
            case u'j':
                for (size_t p = 0; p + 1 < arg.size(); ++p) {
                    if (arg[p] == u'x')
                        alignX = arg[p + 1] == u'c' ? 1 : arg[p + 1] == u'r' ? 2 : arg[p + 1] == u'j' ? 3 : 0;
                    if (arg[p] == u'y') alignY = arg[p + 1] == u'c' ? 1 : arg[p + 1] == u'b' ? 2 : 0;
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
    const f32 verticalShift = alignY == 1 ? -out.height * 0.5f : alignY == 2 ? -out.height : 0;

    if (backgroundSymbol && backgroundFont < sources.size() && sources[backgroundFont]) {
        // 0x516350 emits a type-2 descriptor with FOD UVs. 0x516AB0 turns
        // its unit rectangle into the text or /Fw/+/Fh/ box plus /Fd/ margins.
        const GlyphSource& font = *sources[backgroundFont];
        const auto& uv = font.uv[u8(backgroundSymbol)];
        const f32 width = boxWidth > 0 ? boxWidth : out.width;
        const f32 height = boxHeight > 0 ? boxHeight : out.height;
        GlyphQuad bg;

        bg.x = originX - (alignX == 1 ? out.width * 0.5f : alignX == 2 ? out.width : 0) - backgroundMarginX;
        bg.y = originY + verticalShift - backgroundMarginY;
        bg.width = width + 2 * backgroundMarginX;
        bg.height = height + 2 * backgroundMarginY;
        bg.u0 = uv[0];
        bg.u1 = uv[1];
        bg.v0 = uv[2];
        bg.v1 = uv[3];
        bg.color = backgroundColor;
        bg.textureKey = font.textureKey;
        std::copy(std::begin(font.colorMul), std::end(font.colorMul), std::begin(bg.colorMul));
        bg.character = u16(backgroundSymbol);
        out.glyphs.push_back(bg);
    }

    for (const PositionedGlyph& p : placed) {
        if (p.space) continue;  // 0x48E770 does not emit a visible space quad.
        GlyphQuad q = p.quad;
        const f32 width = lineWidths[p.line];
        q.x += originX - (alignX == 1 ? width * 0.5f : alignX == 2 ? width : 0);
        q.y += originY + verticalShift;
        out.glyphs.push_back(q);
    }

    return out;
}

}  // namespace LyN::Strings
