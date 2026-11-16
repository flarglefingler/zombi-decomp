#pragma once

#include <string>
#include <functional>
#include <vector>

#include "FIRe/Swf/Records.h"

// A text field's HTML text (Flash's htmlText subset) as paragraphs of formatted runs. The shipped
// fields' texts use <p align> and <font face size color letterSpacing kerning> with the entities
// &nbsp; &quot; &apos;; the parser also takes <br>, <b>, <i>, <u>, <textformat> (leading, indent,
// leftmargin, rightmargin), <span> and &lt; &gt; &amp; &#n;, the rest of Flash's tags as plain
// containers [I: FIRe's parser (the HTML strings at 0xD05694) isn't traced; Flash's rules].
namespace LyN::FIRe {

struct TextFormat {
    std::string font;      // the face name
    f32 size = 12;         // pixels
    Rgba color{0, 0, 0, 255};
    f32 letterSpacing = 0; // pixels
    bool kerning = false;
    bool bold = false, italic = false, underline = false;
    u8 align = 0;          // EditTextDef::Align
    f32 leftMargin = 0, rightMargin = 0, indent = 0, leading = 0;  // pixels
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

std::u32string decodeUtf8(const std::string& s);

}  // namespace LyN::FIRe
