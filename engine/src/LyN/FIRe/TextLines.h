#pragma once

#include <vector>
#include <string>
#include <functional>

#include "FIRe/TextLayout.h"
#include "FIRe/Swf/Records.h"

// What a text field is made of, from its HTML to its placed lines (docs/formats/fire.md 4, 4.1):
//   TextFormat, TextRun, TextParagraph   a field's text as paragraphs of runs, each with one format (the HTML
//                                        text parser comes first in this header: the line types use TextFormat)
//   TextChar, TextLine, TextBox          one character of a line with what the layout reads of its format, a line
//                                        of them, and the field's inner rectangle the lines are broken in
//   LineMetrics, LineRun, PlacedLine     a line's height, its runs (a tab alone, or characters of one format) and
//                                        where the placed line starts and ends, in whole twips as the exe does
// Was: TextLines.cpp / TextLines.h (the line layout), HtmlText.cpp / HtmlText.h (the HTML text parser).
// Specified by docs/formats/fire.md 4 (text fields) and 4.1 (the text layout).

namespace LyN::FIRe {

// A text field's HTML text (Flash's htmlText subset) as paragraphs of formatted runs. The shipped
// fields' texts use <p align> and <font face size color letterSpacing kerning> with the entities
// &nbsp; &quot; &apos;; the parser also takes <br>, <b>, <i>, <u>, <textformat> (leading, indent,
// leftmargin, rightmargin), <span> and &lt; &gt; &amp; &#n;, the rest of Flash's tags as plain
// containers [I: FIRe's parser (the HTML strings at 0xD05694) isn't traced; Flash's rules].
struct TextFormat {
    std::string font;      // the face name
    f32 size = 12;         // pixels
    Rgba color{0, 0, 0, 255};
    f32 letterSpacing = 0; // pixels
    bool kerning = false;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    u8 align = 0;          // EditTextDef::Align

    // pixels
    f32 leftMargin = 0;
    f32 rightMargin = 0;
    f32 indent = 0;
    f32 leading = 0;
};

struct TextRun {
    std::u32string text;
    TextFormat format;
};

struct TextParagraph {
    std::vector<TextRun> runs;
    TextFormat format;  // the paragraph's: alignment, margins, indent, leading
};

// HTML parsed over the field's default format (its tag's font, size, colour, alignment, margins,
// indent and leading)
using StyleLookup = std::function<void(const std::string&, TextFormat&)>;
std::vector<TextParagraph> parseHtmlText(const std::string& html, const TextFormat& defaultFormat,
                                         const StyleLookup& style = {});

// Plain text (a field without HTML): '\r' and '\n' end paragraphs
std::vector<TextParagraph> plainText(const std::string& text, const TextFormat& defaultFormat);

std::u32string decodeUtf8(const std::string& utf8);

// A text field's lines as FIRe lays them out (docs/formats/fire.md 4): the characters of a paragraph
// split into lines at the field's width, each line's height, its runs and where they start. All of
// it in whole twips, as the exe's integers: the character records (6 bytes: code, flags, format),
// the line records (0xB16040 breaks them, 0xB12270 measures them), the runs of 0xB11930 and the
// pen of 0xB13630. Left to right only (the right to left branches, +0x378, are Arabic and Hebrew
// fields, which no shipped movie has).
// One character of a line, with what the layout reads of its format
struct TextChar {
    char32_t code = 0;
    const Font* font = nullptr;
    const Glyph* glyph = nullptr;  // the .ffd's glyph for the code (also the advance's); null: not in the font
    const TextFormat* format = nullptr;
    i32 sizeTw = 0;     // the format's size in twips
    i32 spacingTw = 0;  // its letter spacing in twips (the field's +0x368 is 0)

    // the glyph's advance in twips without the spacing: DefineFont3's x the size >> 10, / 20 (0xB4F4A0)
    i32 advance = 0;
};

struct TextLine {
    std::vector<TextChar> chars;
    const TextFormat* paragraph = nullptr;  // the paragraph's format (alignment, margins, indent, leading)
};

// The field's inner rectangle (0xB13A80: its rectangle inset 40 twips), the lines' limits
struct TextBox {
    // +0x168 .. +0x174
    i32 left = 0;
    i32 right = 0;
    i32 top = 0;
    i32 bottom = 0;

    bool wordWrap = false;
    bool password = false;
    bool complexBreaks = false;  // the field's font has a language code (0xB17D10)

    // +0x1b0
    i32 width() const { return right - left; }

    // +0x1b4
    i32 height() const { return bottom - top; }
};

// A line's height (0xB12270)
struct LineMetrics {
    i32 ascent = 0;
    i32 descent = 0;
    i32 leading = 0;

    i32 total() const { return ascent + descent + leading; }
};

// A format's ascent and descent in twips (0xB4F210 for a DefineFont3 font): the layout's value x the
// size >> 10, / 20, truncated; the tab stops' interval (ascent + descent) >> 1 x 4
i32 formatAscent(const Font* font, i32 sizeTw);
i32 formatDescent(const Font* font, i32 sizeTw);
i32 tabInterval(const Font* font, i32 sizeTw);

// The width of a run of characters (0xB4F4A0): their advances and the letter spacing after each
// but the last
i32 runWidth(const TextChar* chars, size_t count);

// The paragraphs as lines, broken at the box's width when it wraps (0xB19EE0, 0xB16040). `empty`
// gives the metrics of a line with no characters (the field's default format: 0xB12270's +0xC0,
// +0xC4, +0xB8)
void breakLines(std::vector<TextLine>& lines, const TextBox& box);

// A line's height (0xB12270); `empty` for a line without characters
LineMetrics lineMetrics(const TextLine& line, const LineMetrics& empty);

// Where a line's runs are (0xB11930, 0xB13630): `previous` is the line above (null for the first),
// whose last character says whether this one begins a paragraph and takes its indent
struct LineRun {
    size_t first = 0;
    size_t count = 0;
    bool tab = false;
    i32 width = 0;  // twips
    i32 x = 0;      // from the box's left, with the alignment
};

struct PlacedLine {
    std::vector<LineRun> runs;
    i32 start = 0;  // where the text starts, from the box's left, with the alignment
    i32 end = 0;    // where it ends
};

PlacedLine placeLine(const TextLine& line, const TextLine* previous, const TextBox& box);

}  // namespace LyN::FIRe
