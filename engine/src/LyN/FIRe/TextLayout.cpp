#include "FIRe/TextLayout.h"

#include <algorithm>
#include <cmath>

#include "FIRe/DisplayList/TextField.h"
#include "FIRe/Font.h"
#include "FIRe/HtmlText.h"
#include "FIRe/Movie.h"
#include "FIRe/Swf/EditText.h"
#include "FIRe/TextLines.h"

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

}  // namespace LyN::FIRe
