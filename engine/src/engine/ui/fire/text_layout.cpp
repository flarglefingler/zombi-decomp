#include "fire/text_layout.h"

#include <algorithm>
#include <cmath>

#include "fire/swf/edit_text.h"
#include "fire/font.h"
#include "fire/html_text.h"
#include "fire/movie.h"
#include "fire/display_list/text_field.h"

namespace fire {

namespace {

// The field's rectangle inset 40 twips (2 pixels) on every side (0xB13A80 -> 0xB04670(0x28)): the
// text's origin
constexpr i32 kGutter = 40;
// DefineFont3's layout units: 1/20 of a 1024 em
constexpr f32 kFontUnits = 1024.0f * 20.0f;

struct Placed {
    char32_t c;
    const Font* font;
    const Glyph* glyph;
    const TextFormat* format;
    i32 x;        // pen, from the line's start (twips)
    i32 advance;  // twips, with the letter spacing after it
    i32 spacing;  // the letter spacing in it (none after a line's last glyph)
};

struct Line {
    std::vector<Placed> glyphs;
    i32 width = 0;  // twips, without the trailing spaces and the last glyph's letter spacing
    f32 ascent = 0, descent = 0, leading = 0;  // twips
    const TextFormat* paragraph = nullptr;
    bool first = false;  // the paragraph's first line (its indent)
};

bool isSpace(char32_t c) { return c == U' ' || c == U'\t' || c == U' '; }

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

i32 twips(f32 px) { return i32(std::lround(px * 20.0f)); }

// A line's height (0xB12270): the largest ascent and descent of its formats, and the format's
// leading (not the font's) [I: the formats' ascent (+0x88) and descent (+0x8C) as DefineFont3's
// at the format's size]
void addMetrics(Line& l, const Font* font, const TextFormat& f) {
    if (!font) return;
    l.ascent = std::max(l.ascent, font->ascent() / kFontUnits * f.size * 20.0f);
    l.descent = std::max(l.descent, font->descent() / kFontUnits * f.size * 20.0f);
    l.leading = std::max(l.leading, f.leading * 20.0f);
}

// A glyph's advance: DefineFont3's advance x the size >> 10, / 20 (in twips), then the letter
// spacing [V the formula; I the units]
i32 advanceOf(const Glyph* g, const TextFormat& f) {
    if (!g) return 0;  // [I] a character the font lacks takes no room
    const i32 sizeTw = twips(f.size);
    return ((i32(g->advance) * sizeTw) >> 10) / 20;
}

// A tab's default stop interval (0xB11930 at 0xB11ECF, the format's +0x90 x 4): +0x90 is half the
// format's ascent and descent (0xB4F210, for a DefineFont3 font, tag 0x4B: each (the layout's value
// x the size in twips) / 1024, / 20, truncated; (ascent + descent) >> 1); 0 without a font
i32 tabInterval(const Font* font, const TextFormat& f) {
    if (!font) return 0;
    const i32 sizeTw = twips(f.size);
    const i32 ascent = i32(f64(i32(font->ascent()) * sizeTw / 1024) / 20.0);
    const i32 descent = i32(f64(i32(font->descent()) * sizeTw / 1024) / 20.0);
    return ((ascent + descent) >> 1) * 4;
}

// The paragraphs as lines: each glyph's pen from its line's start, wrapped at spaces when the
// field wraps [I: Flash's rule; FIRe's line breaking (0xB12270's callers) isn't read]. A tab (but
// in a password field, the flags' 0x10) moves the pen to the next default stop: the next multiple
// of its format's interval of the pen counted from the field's origin (0xB11930: the text rect's
// left, +0x168, with the left margin and the first line's indent), `origin` here. [I] Explicit tab
// stops (a format's list, local_2c[0] / [1]) aren't parsed, so every tab takes the default stops
std::vector<Line> breakLines(const std::vector<TextParagraph>& paragraphs, const FontLookup& fonts, u16 fieldFont, bool wrap,
                             i32 width, i32 origin, bool password) {
    std::vector<Line> lines;
    for (const TextParagraph& p : paragraphs) {
        const i32 avail = width - twips(p.format.leftMargin) - twips(p.format.rightMargin);
        Line line;
        line.paragraph = &p.format;
        line.first = true;
        addMetrics(line, fonts(p.format.font, fieldFont), p.format);  // an empty paragraph is still a line
        i32 pen = twips(p.format.indent);
        size_t lastBreak = 0;  // the line can break after its last space
        for (const TextRun& run : p.runs) {
            const Font* font = fonts(run.format.font, fieldFont);
            addMetrics(line, font, run.format);
            const i32 spacing = twips(run.format.letterSpacing);
            for (const char32_t c : run.text) {
                const Glyph* g = font ? font->glyph(c) : nullptr;
                i32 adv = advanceOf(g, run.format) + spacing;
                if (c == U'\t' && !password) {
                    // 0xB11ECF: ((pen + interval) / interval) x interval, the pen from the origin
                    const i32 interval = tabInterval(font, run.format);
                    const i32 at = origin + twips(p.format.leftMargin) + pen;
                    adv = interval != 0 ? ((at + interval) / interval) * interval - at : 0;
                    g = nullptr;  // (no quad: the run's advance only)
                }
                if (wrap && !isSpace(c) && pen + adv - spacing > avail && lastBreak > 0) {
                    Line next;
                    next.paragraph = &p.format;
                    next.glyphs.assign(line.glyphs.begin() + lastBreak, line.glyphs.end());
                    line.glyphs.resize(lastBreak);
                    const i32 shift = next.glyphs.empty() ? 0 : next.glyphs.front().x;
                    for (Placed& pl : next.glyphs) {
                        pl.x -= shift;
                        addMetrics(next, pl.font, *pl.format);
                    }
                    addMetrics(next, font, run.format);
                    lines.push_back(std::move(line));
                    line = std::move(next);
                    pen = line.glyphs.empty() ? 0 : line.glyphs.back().x + line.glyphs.back().advance;
                    lastBreak = 0;
                }
                line.glyphs.push_back({c, font, g, &run.format, pen, adv, spacing});
                pen += adv;
                if (isSpace(c)) lastBreak = line.glyphs.size();
            }
        }
        lines.push_back(std::move(line));
    }
    // each line's width: to its last glyph's advance, without its trailing spaces nor the letter
    // spacing after its last glyph (added after every glyph but the last)
    for (Line& l : lines) {
        size_t end = l.glyphs.size();
        while (end > 0 && isSpace(l.glyphs[end - 1].c)) end--;
        l.width = end ? l.glyphs[end - 1].x + l.glyphs[end - 1].advance - l.glyphs[end - 1].spacing : 0;
    }
    return lines;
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

}  // namespace

TextLayout layoutText(const TextField& field, const FontLookup& fonts) {
    TextLayout out;
    const EditTextDef& def = field.def();
    TextFormat base = defaultFormat(field);
    applyFormat(base, field.newFormat());  // the default for the text (setNewTextFormat, textColor)
    std::vector<TextParagraph> paragraphs = field.html() ? parseHtmlText(field.text(), base,
        [&](const std::string& selector, TextFormat& format) {
            const auto found = field.styles().find(selector);
            if (found == field.styles().end()) return;
            const auto& style = found->second;
            if (style.font) format.font = *style.font;
            if (style.size) format.size = *style.size;
            if (style.color) format.color = *style.color;
            if (style.bold) format.bold = *style.bold;
            if (style.italic) format.italic = *style.italic;
            if (style.underline) format.underline = *style.underline;
            if (style.align) format.align = *style.align;
            if (style.leading) format.leading = *style.leading;
            if (style.letterSpacing) format.letterSpacing = *style.letterSpacing;
            if (style.leftMargin) format.leftMargin = *style.leftMargin;
            if (style.rightMargin) format.rightMargin = *style.rightMargin;
            if (style.indent) format.indent = *style.indent;
        }) : plainText(field.text(), base);
    for (TextParagraph& p : paragraphs) {  // over the text there is (setTextFormat, textColor)
        applyFormat(p.format, field.currentFormat());
        for (TextRun& r : p.runs) applyFormat(r.format, field.currentFormat());
    }
    const Rect& rect = field.bounds();
    i32 xMin = rect.xMin, xMax = rect.xMax;
    const i32 yMin = rect.yMin;
    const bool autoSize = field.autoSize() != TextField::kNone;
    const bool wrap = field.wordWrap();
    const std::vector<Line> lines =
        breakLines(paragraphs, fonts, def.fontId, wrap, xMax - xMin - 2 * kGutter, xMin + kGutter, def.has(EditTextDef::kPassword));

    f32 textHeight = 0;
    i32 textWidth = 0;
    for (size_t i = 0; i < lines.size(); i++) {
        const Line& l = lines[i];
        textWidth = std::max(textWidth, l.width + twips(l.paragraph->leftMargin) + twips(l.paragraph->rightMargin));
        textHeight += l.ascent + l.descent + (i + 1 < lines.size() ? l.leading : 0.0f);
    }
    out.textWidth = textWidth / 20.0f;
    out.textHeight = textHeight / 20.0f;
    // [I] Flash's autoSize: a field without word wrap takes its text's width about the edge or the
    // centre it keeps, and its height (FIRe's isn't traced)
    if (autoSize && !wrap) {
        const i32 w = textWidth + 2 * kGutter;
        if (field.autoSize() == TextField::kCenter)
            xMin = (xMin + xMax - w) / 2;
        else if (field.autoSize() == TextField::kRight)
            xMin = xMax - w;
        xMax = xMin + w;
    }
    out.bounds = {xMin, xMax, yMin, autoSize ? yMin + i32(std::lround(textHeight)) + 2 * kGutter : rect.yMax};

    f32 top = f32(yMin + kGutter);  // the line's top: the origin + the lines above
    for (const Line& l : lines) {
        const TextFormat& pf = *l.paragraph;
        const i32 lineLeft = xMin + kGutter + twips(pf.leftMargin);
        const i32 avail = xMax - xMin - 2 * kGutter - twips(pf.leftMargin) - twips(pf.rightMargin);
        // [I] the line's start by its alignment, Flash's rule (FIRe's 0xB11930 isn't read)
        i32 x = lineLeft;  // left, and justify
        if (pf.align == EditTextDef::kRight)
            x = lineLeft + avail - l.width;
        else if (pf.align == EditTextDef::kCenter)
            x = lineLeft + (avail - l.width) / 2;
        for (const Placed& pl : l.glyphs) {
            // spaces advance without a quad
            if (!pl.glyph || pl.c == U' ' || pl.c == U' ' || pl.glyph->w <= 0 || pl.glyph->h <= 0) continue;
            const Glyph& g = *pl.glyph;
            // the quad (0xC3E180): the glyph's box x the size in twips x 4 / the atlas em x 20, in
            // quarter pixels, from the pen at the line's top (the baseline less the font's
            // ascent), the pen's x rounded to a whole pixel, its y not
            const f32 s = twips(pl.format->size) * 1.0f / pl.font->atlasEm20();  // pixels per atlas pixel
            const i32 pen = ((x + pl.x) * 4 / 20 + 2) >> 2 << 2;                 // quarter pixels, rounded
            GlyphQuad q;
            q.font = pl.font;
            q.page = g.page;
            q.x0 = pen * 5.0f + g.x * s * 20.0f;
            q.y0 = top + g.y * s * 20.0f;
            q.x1 = q.x0 + g.w * s * 20.0f;
            q.y1 = q.y0 + g.h * s * 20.0f;
            q.u0 = g.u0;
            q.v0 = g.v0;
            q.u1 = g.u1;
            q.v1 = g.v1;
            q.rotated = g.rotated();
            // the format's colour, opaque (its record's +0x78 with A = 255)
            q.color = Rgba{pl.format->color.r, pl.format->color.g, pl.format->color.b, 255};
            out.quads.push_back(q);
        }
        top += l.ascent + l.descent + l.leading;
    }
    return out;
}

}  // namespace fire
