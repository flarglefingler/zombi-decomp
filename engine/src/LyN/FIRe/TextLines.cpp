#include "FIRe/TextLines.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>

#include "FIRe/Swf/EditText.h"
#include "FIRe/TextLayout.h"

// The line layout of a text field, and the HTML text parser that feeds it (docs/formats/fire.md 4, 4.1):
//   breakLines, wrapLine      the paragraphs' lines broken at the box's width (0xB19EE0, 0xB16040)
//   lineMetrics, formatAscent, formatDescent, tabInterval   a line's height from its characters' formats (0xB12270)
//   placeLine, runWidth       the runs of a line, their widths and x (0xB11930, 0xB13630, 0xB4F4A0)
//   parseHtmlText, plainText, decodeUtf8   a field's text as paragraphs of formatted runs (Flash's htmlText subset)
// Was: TextLines.cpp (the line layout) / HtmlText.cpp (the HTML text parser); their headers are folded into
// TextLines.h. The parts stay in this order.

namespace LyN::FIRe {

namespace {

// Units of the layout: the exe's integers are whole twips, 1/20 of a pixel (docs/formats/fire.md 4.1)
constexpr f32 kTwipsPerPixel = 20.0f;
constexpr f64 kTwipsPerPixelDouble = 20.0;

// Characters the layout tells apart
constexpr char32_t kCharTab = 9;
constexpr char32_t kCharLineFeed = 10;
constexpr char32_t kCharCarriageReturn = 13;
constexpr char32_t kCharSpace = 0x20;
constexpr char32_t kCharNoBreakSpace = 0xa0;

// A font's ascent and descent in twips (0xB4F210): the font's value x the size >> 10, rounded toward zero (the
// sign's bits added before the shift), / 20
constexpr i32 kFontScaleShift = 10;
constexpr i32 kFontScaleRoundMask = 0x3ff;  // (1 << kFontScaleShift) - 1
constexpr i32 kSignBitShift = 31;

// The tab stops' interval is (ascent + descent) >> 1 x 4
constexpr i32 kTabStopMultiplier = 4;

// A run's width adds each character's advance in its low 16 bits (0xB4F4A0)
constexpr i32 kLowHalfMask = 0xffff;

// UTF-8: the lead byte's class (its top bits), the payload bits of each class, and 6 payload bits a continuation byte
constexpr i32 kUtf8FourByteLead = 0xF0;
constexpr i32 kUtf8ThreeByteLead = 0xE0;
constexpr i32 kUtf8TwoByteLead = 0xC0;
constexpr i32 kUtf8FourByteLeadBits = 0x07;
constexpr i32 kUtf8ThreeByteLeadBits = 0x0F;
constexpr i32 kUtf8TwoByteLeadBits = 0x1F;
constexpr i32 kUtf8ContinuationBits = 0x3F;
constexpr i32 kUtf8ContinuationShift = 6;

// The HTML parser: the first code point past ASCII, which a tag's or an entity's name is read as '?' from
constexpr char32_t kFirstNonAscii = 0x80;

// [I] an entity (&name;) reads at most this many characters from the '&' to the ';' (Flash's parser isn't traced)
constexpr size_t kMaxEntityLength = 10;

// Number bases of the numeric entities (&#n;, &#xn;) and of '#rrggbb' colours
constexpr i32 kHexRadix = 16;
constexpr i32 kDecimalRadix = 10;

// A colour's channels in the 0xRRGGBB value of a font tag's color attribute
constexpr u32 kColorRedShift = 16;
constexpr u32 kColorGreenShift = 8;

i32 twips(f32 px) { return i32(std::lround(px * kTwipsPerPixel)); }

bool isNewline(char32_t character) { return character == kCharLineFeed || character == kCharCarriageReturn; }

bool isBlank(char32_t character) { return character == kCharSpace || character == kCharNoBreakSpace; }

// Two characters share a format record when everything a record holds is equal (FIRe's records are
// kept once each: the runs of 0xB11930 are the characters with the same format index)
bool sameFormat(const TextChar& first, const TextChar& second) {
    if (first.format == second.format) return true;

    const TextFormat& firstFormat = *first.format;
    const TextFormat& secondFormat = *second.format;

    return firstFormat.font == secondFormat.font && first.sizeTw == second.sizeTw &&
           firstFormat.color.r == secondFormat.color.r && firstFormat.color.g == secondFormat.color.g &&
           firstFormat.color.b == secondFormat.color.b && firstFormat.color.a == secondFormat.color.a &&
           first.spacingTw == second.spacingTw && firstFormat.kerning == secondFormat.kerning &&
           firstFormat.bold == secondFormat.bold && firstFormat.italic == secondFormat.italic &&
           firstFormat.underline == secondFormat.underline;
}

bool isTab(const TextChar& character, const TextBox& box) { return character.code == kCharTab && !box.password; }

// A line begins a paragraph, so takes the format's indent, when the line above is empty or ends
// with a newline (0xB11930, 0xB12A10); the first line has none above
bool beginsParagraph(const TextLine* previous) {
    if (!previous || previous->chars.empty()) return true;

    return isNewline(previous->chars.back().code);
}

// A line's left indent in twips: the format's indent on a paragraph's first line (the block indent
// and the bullet's 36 pixels are not in the engine's formats)
i32 indentOf(const TextLine& line, const TextLine* previous) {
    return beginsParagraph(previous) ? twips(line.paragraph->indent) : 0;
}

// Where the pen is after the characters [from, to) of the line (0xB12A10 with its alignment off): in
// the box's coordinates counted from its left, the pen having started at the line's indent and left
// margin, a tab moving it to the next stop; `relative` takes that start away. The start is not
// the range's own: a range from the middle of a line begins at the line's start, as in the exe
i32 measure(const std::vector<TextLine>& lines, size_t index, const TextBox& box, size_t from, size_t to,
            bool relative) {
    const TextLine& line = lines[index];
    const TextLine* previous = index ? &lines[index - 1] : nullptr;
    size_t charCount = line.chars.size();

    if (charCount && isNewline(line.chars.back().code)) charCount--;

    const i32 indent = indentOf(line, previous);
    const i32 leftMargin = twips(line.paragraph->leftMargin);

    i32 start = box.left + std::max(0, indent + leftMargin);
    if (box.right <= start) start = box.right;

    i64 pen = start;
    size_t i = from;
    while (i < charCount && i < to) {
        const TextChar& character = line.chars[i];
        if (isTab(character, box)) {
            const i32 interval = tabInterval(character.font, character.sizeTw);
            if (interval != 0) pen = ((pen + interval) / interval) * interval;

            i++;
            continue;
        }

        size_t j = i;
        while (j < charCount && j < to && !isTab(line.chars[j], box) && sameFormat(line.chars[j], character)) {
            j++;
        }

        pen += runWidth(&line.chars[i], j - i);
        i = j;
    }

    return i32(relative ? pen - start : pen);
}

// The characters of a line after `index`, 0 past the end
char32_t after(const TextLine& line, size_t index) {
    return index + 1 < line.chars.size() ? line.chars[index + 1].code : 0;
}

// 0xB16040: breaks the line `index` of a field that wraps, at the last place before the box's
// right edge that the breaker (text_break.h) allows: from an estimate of where that is it looks for
// a break, then walks back to the last break that fits or forward to the last that does, and as a
// last resort between characters. The spaces after the break stay on the line, with one newline.
// Returns whether the line was split (the rest is the next line)
// Left whole although it is long: its steps (the limits, the first look for a break, the walk back, the walk forward,
// the split) share a dozen locals, and every cut tried (the split as a function of its own) made the compiler lay out
// breakLines (which inlines this) differently, so it is not a pure rewrite
bool wrapLine(std::vector<TextLine>& lines, size_t index, const TextBox& box, i32 averageWidth) {
    const i32 charCount = i32(lines[index].chars.size());
    if (charCount < 1) return false;

    const TextFormat& paragraph = *lines[index].paragraph;
    const TextLine& line = lines[index];

    const i32 rightMargin = twips(paragraph.rightMargin);
    const i32 leftMargin = twips(paragraph.leftMargin);

    i32 limit = box.right - rightMargin;
    if (limit < box.left) limit = box.left;

    i32 startX = box.right;
    if (box.left + leftMargin < startX) startX = box.left + leftMargin;
    if (limit < startX) limit = startX;

    i32 newline = charCount - 1;  // local_28: the line's last place, before its first newline
    for (i32 i = 0; i < charCount; i++) {
        if (isNewline(line.chars[i].code)) {
            newline = i;
            break;
        }
    }

    i32 estimate = newline;
    if (averageWidth > 0) {
        estimate = (limit - startX) / averageWidth;
        if (estimate == 0)
            estimate = newline;
        else if (estimate - 1 != 0)
            estimate = estimate - 1;

        if (charCount <= estimate || newline < estimate) estimate = newline;
    }

    // the first look for a break, back from the estimate (0xB50840)
    i32 breakAt = estimate;
    bool found = false;
    for (i32 k = estimate; k >= 0; k--) {
        if (breakFirstSearch(line.chars[k].code, after(line, k))) {
            found = true;
            breakAt = k;
            break;
        }
    }

    if (!found) breakAt = estimate;

    const bool complex = box.complexBreaks;
    auto relative = [&](i32 from, i32 to) { return i64(measure(lines, index, box, size_t(from), size_t(to), true)); };

    i64 width = measure(lines, index, box, 0, size_t(std::min(breakAt + 1, charCount)), false);
    i32 lineEnd = 0;  // local_28: the last character on the line

    if (width > limit) {
        if (found) {
            // back through the breaks until the text up to one fits
            while (width > limit && breakAt - 1 >= 0) {
                i32 k = breakAt - 1;
                bool foundBreak = false;
                for (; k >= 0; k--) {
                    if (breakBetween(line.chars[k].code, after(line, k), complex)) {
                        foundBreak = true;
                        break;
                    }
                }

                if (!foundBreak) break;

                width -= relative(k + 1, std::min(breakAt + 1, charCount));
                breakAt = k;
            }
        }

        // then character by character
        while (width > limit && breakAt >= 1) {
            width -= relative(breakAt, std::min(breakAt + 1, charCount));
            breakAt--;
        }

        lineEnd = breakAt;
    } else {
        // forward through the breaks while the text up to one still fits
        bool forward = false;
        i32 current = breakAt;
        for (;;) {
            breakAt = current;
            auto remainderFits = [&]() {
                return breakAt < newline && relative(breakAt + 1, std::min(newline + 1, charCount)) + width < limit;
            };

            if (limit <= width) {
                lineEnd = (!forward && remainderFits()) ? newline : breakAt;
                break;
            }

            i32 k = breakAt + 1;
            bool none = newline < k;
            if (!none) {
                for (;;) {
                    if (breakBetween(line.chars[k].code, after(line, k), complex)) break;

                    k++;
                    if (newline < k) {
                        none = true;
                        break;
                    }
                }
            }

            if (none) {
                lineEnd = remainderFits() ? newline : breakAt;
                break;
            }

            forward = true;
            width += relative(breakAt + 1, std::min(k + 1, charCount));
            current = k;
            if (!(width <= limit)) {
                lineEnd = breakAt;
                break;
            }
        }
    }

    // the spaces after the break stay, and one newline
    i32 keep = lineEnd;
    for (i32 i = keep + 1; i < charCount; i++) {
        const char32_t character = line.chars[keep + 1].code;
        if (isNewline(character)) {
            keep++;
            break;
        }

        if (!isBlank(character)) break;

        keep++;
    }

    keep++;
    if (keep < 0 || charCount <= keep) return false;

    TextLine rest;
    rest.paragraph = lines[index].paragraph;
    rest.chars.assign(lines[index].chars.begin() + keep, lines[index].chars.end());
    lines[index].chars.resize(size_t(keep));
    lines.insert(lines.begin() + index + 1, std::move(rest));

    return true;
}

}  // namespace

i32 formatAscent(const Font* font, i32 sizeTw) {
    if (!font) return 0;

    const i32 product = i32(font->ascent()) * sizeTw;
    const i32 scaled = (product + ((product >> kSignBitShift) & kFontScaleRoundMask)) >> kFontScaleShift;

    return i32(f64(scaled) / kTwipsPerPixelDouble);
}

i32 formatDescent(const Font* font, i32 sizeTw) {
    if (!font) return 0;

    const i32 product = i32(font->descent()) * sizeTw;
    const i32 scaled = (product + ((product >> kSignBitShift) & kFontScaleRoundMask)) >> kFontScaleShift;

    return i32(f64(scaled) / kTwipsPerPixelDouble);
}

i32 tabInterval(const Font* font, i32 sizeTw) {
    if (!font) return 0;

    return ((formatAscent(font, sizeTw) + formatDescent(font, sizeTw)) >> 1) * kTabStopMultiplier;
}

i32 runWidth(const TextChar* chars, size_t count) {
    i32 total = 0;
    for (size_t i = 0; i < count; i++) {
        const TextChar& character = chars[i];
        if (!character.glyph) continue;  // [I] a character the font lacks takes no room

        i32 advance = character.advance;
        if (i != count - 1) advance += character.spacingTw;

        total += advance & kLowHalfMask;
    }

    return total;
}

void breakLines(std::vector<TextLine>& lines, const TextBox& box) {
    if (!box.wordWrap) return;

    // the estimate's average character width (0xB19EE0): the unbroken text's width over its
    // characters, taken from the first line the breaker is given [I: the exe's text is one record,
    // the paragraphs' widths summed here]
    i64 totalWidth = 0;
    i64 totalChars = 0;
    for (size_t i = 0; i < lines.size(); i++) {
        totalWidth += measure(lines, i, box, 0, lines[i].chars.size(), true);
        totalChars += i64(lines[i].chars.size());
    }

    const i32 average = totalChars > 0 ? i32(totalWidth / totalChars) : 0;
    for (size_t i = 0; i < lines.size(); i++) {
        wrapLine(lines, i, box, average);
    }
}

LineMetrics lineMetrics(const TextLine& line, const LineMetrics& empty) {
    LineMetrics metrics;
    if (line.chars.empty()) {
        metrics = empty;
    } else {
        i32 leading = 0;
        const TextChar* previous = nullptr;
        for (const TextChar& character : line.chars) {
            if (!previous || !sameFormat(*previous, character)) {
                metrics.ascent = std::max(metrics.ascent, formatAscent(character.font, character.sizeTw));
                metrics.descent = std::max(metrics.descent, formatDescent(character.font, character.sizeTw));
                leading = twips(character.format->leading);
            }

            previous = &character;
        }

        metrics.leading = leading;
    }

    if (metrics.leading == 0) metrics.leading = twips(line.paragraph->leading);

    return metrics;
}

PlacedLine placeLine(const TextLine& line, const TextLine* previous, const TextBox& box) {
    PlacedLine placed;
    const TextFormat& paragraph = *line.paragraph;
    const i32 indent = indentOf(line, previous);
    const i32 leftMargin = twips(paragraph.leftMargin);
    const i32 rightMargin = twips(paragraph.rightMargin);

    // the characters to the line's end less its trailing blanks and newlines, one at least
    size_t count = line.chars.size();
    while (count > 1 && (isBlank(line.chars[count - 1].code) || isNewline(line.chars[count - 1].code))) {
        count--;
    }

    // the runs: a tab alone, else the characters of one format (0xB11930); a tab moves the pen
    // from the box's left and the line's margin and indent to its next stop
    i64 pen = std::min<i64>(box.right, i64(box.left) + leftMargin + indent);
    i32 total = 0;
    for (size_t i = 0; i < count;) {
        LineRun run;
        run.first = i;

        const TextChar& character = line.chars[i];
        if (isTab(character, box)) {
            const i32 interval = tabInterval(character.font, character.sizeTw);
            i64 next = pen;
            if (interval != 0) next = ((pen + interval) / interval) * interval;

            run.tab = true;
            run.count = 1;
            run.width = i32(next - pen);
            pen = next;
            i++;
        } else {
            size_t j = i;
            while (j < count && !isTab(line.chars[j], box) && sameFormat(line.chars[j], character)) {
                j++;
            }

            run.count = j - i;
            run.width = runWidth(&line.chars[i], run.count);
            pen += run.width;
            i = j;
        }

        total += run.width;
        placed.runs.push_back(run);
    }

    // where the text starts (0xB13630): the indent and left margin, kept inside the box; then the
    // alignment moves it by the room left when that is any (right: one twip less)
    const i32 width = box.width();
    const i32 start = std::min(indent + leftMargin, width);
    i32 room = (width - start) - rightMargin;

    if (room < 0) room = 0;

    const i32 end = start + total;
    i32 offset = 0;
    if (paragraph.align == EditTextDef::kRight)
        offset = (room - end) + start - 1;
    else if (paragraph.align == EditTextDef::kCenter)
        offset = ((room - end) + start) >> 1;

    if (offset <= 0) offset = 0;

    i32 penX = start + offset;
    placed.start = penX;
    for (LineRun& run : placed.runs) {
        run.x = penX;
        penX += run.width;
    }

    placed.end = penX;

    return placed;
}

std::u32string decodeUtf8(const std::string& utf8) {
    std::u32string decoded;
    for (size_t i = 0; i < utf8.size();) {
        const u8 lead = u8(utf8[i]);
        u32 codePoint = lead;
        size_t length = 1;

        if (lead >= kUtf8FourByteLead && i + 3 < utf8.size()) {
            codePoint = (lead & kUtf8FourByteLeadBits) << (3 * kUtf8ContinuationShift) |
                        (u8(utf8[i + 1]) & kUtf8ContinuationBits) << (2 * kUtf8ContinuationShift) |
                        (u8(utf8[i + 2]) & kUtf8ContinuationBits) << kUtf8ContinuationShift |
                        (u8(utf8[i + 3]) & kUtf8ContinuationBits);
            length = 4;
        } else if (lead >= kUtf8ThreeByteLead && i + 2 < utf8.size()) {
            codePoint = (lead & kUtf8ThreeByteLeadBits) << (2 * kUtf8ContinuationShift) |
                        (u8(utf8[i + 1]) & kUtf8ContinuationBits) << kUtf8ContinuationShift |
                        (u8(utf8[i + 2]) & kUtf8ContinuationBits);
            length = 3;
        } else if (lead >= kUtf8TwoByteLead && i + 1 < utf8.size()) {
            codePoint =
                (lead & kUtf8TwoByteLeadBits) << kUtf8ContinuationShift | (u8(utf8[i + 1]) & kUtf8ContinuationBits);
            length = 2;
        }

        decoded += char32_t(codePoint);
        i += length;
    }

    return decoded;
}

namespace {

std::string lower(std::string text) {
    for (char& character : text) {
        character = char(std::tolower(u8(character)));
    }

    return text;
}

struct Tag {
    std::string name;  // lower case, without the '/'
    bool closing = false;
    std::vector<std::pair<std::string, std::string>> attributes;  // lower-case names

    const std::string* attribute(const char* attributeName) const {
        for (const auto& [key, value] : attributes) {
            if (key == attributeName) return &value;
        }

        return nullptr;
    }
};

Tag parseTag(const std::string& body) {
    Tag tag;
    size_t i = 0;
    while (i < body.size() && std::isspace(u8(body[i]))) {
        i++;
    }

    if (i < body.size() && body[i] == '/') {
        tag.closing = true;
        i++;
    }

    const size_t nameStart = i;
    while (i < body.size() && !std::isspace(u8(body[i])) && body[i] != '/') {
        i++;
    }

    tag.name = lower(body.substr(nameStart, i - nameStart));
    while (i < body.size()) {
        while (i < body.size() && (std::isspace(u8(body[i])) || body[i] == '/')) {
            i++;
        }

        const size_t keyStart = i;
        while (i < body.size() && body[i] != '=' && !std::isspace(u8(body[i]))) {
            i++;
        }

        std::string key = lower(body.substr(keyStart, i - keyStart));
        while (i < body.size() && std::isspace(u8(body[i]))) {
            i++;
        }

        std::string value;
        if (i < body.size() && body[i] == '=') {
            i++;
            while (i < body.size() && std::isspace(u8(body[i]))) {
                i++;
            }

            if (i < body.size() && (body[i] == '"' || body[i] == '\'')) {
                const char quote = body[i++];
                const size_t valueStart = i;
                while (i < body.size() && body[i] != quote) {
                    i++;
                }

                value = body.substr(valueStart, i - valueStart);
                i++;
            } else {
                const size_t valueStart = i;
                while (i < body.size() && !std::isspace(u8(body[i]))) {
                    i++;
                }

                value = body.substr(valueStart, i - valueStart);
            }
        }

        if (!key.empty()) tag.attributes.push_back({std::move(key), std::move(value)});
    }

    return tag;
}

// An entity's character ("lt" -> '<'), 0 if unknown
char32_t entity(const std::string& name) {
    if (name == "lt") return U'<';
    if (name == "gt") return U'>';
    if (name == "amp") return U'&';
    if (name == "quot") return U'"';
    if (name == "apos") return U'\'';
    if (name == "nbsp") return kCharNoBreakSpace;

    if (name.size() > 1 && name[0] == '#') {
        if (name[1] == 'x' || name[1] == 'X') return char32_t(std::strtoul(name.c_str() + 2, nullptr, kHexRadix));

        return char32_t(std::strtoul(name.c_str() + 1, nullptr, kDecimalRadix));
    }

    return 0;
}

Rgba parseColor(const std::string& text, Rgba keep) {
    if (text.size() < 2 || text[0] != '#') return keep;

    const u32 rgb = u32(std::strtoul(text.c_str() + 1, nullptr, kHexRadix));

    return Rgba{u8(rgb >> kColorRedShift), u8(rgb >> kColorGreenShift), u8(rgb), keep.a};
}

class Builder {
public:
    explicit Builder(const TextFormat& defaultFormat) {
        paragraphs_.push_back({{}, defaultFormat});
        fresh_ = true;
    }

    // A new paragraph unless the current one is fresh (nothing in it and not ended)
    void startParagraph(const TextFormat& format) {
        if (fresh_) {
            paragraphs_.back().format = format;
        } else {
            paragraphs_.push_back({{}, format});
        }

        fresh_ = true;
        ended_ = false;
    }

    void breakLine(const TextFormat& format) {
        paragraphs_.push_back({{}, format});
        fresh_ = false;  // a <br> line exists even when it stays empty
        ended_ = false;
    }

    void endParagraph() { ended_ = true; }

    void text(const std::u32string& content, const TextFormat& format) {
        if (content.empty()) return;
        if (ended_) startParagraph(paragraphs_.back().format);

        TextParagraph& paragraph = paragraphs_.back();
        if (!paragraph.runs.empty() && sameFormat(paragraph.runs.back().format, format))
            paragraph.runs.back().text += content;
        else
            paragraph.runs.push_back({content, format});

        fresh_ = false;
    }

    std::vector<TextParagraph> take() { return std::move(paragraphs_); }

private:
    static bool sameFormat(const TextFormat& first, const TextFormat& second) {
        return first.font == second.font && first.size == second.size && first.color.r == second.color.r &&
               first.color.g == second.color.g && first.color.b == second.color.b && first.color.a == second.color.a &&
               first.letterSpacing == second.letterSpacing && first.kerning == second.kerning &&
               first.bold == second.bold && first.italic == second.italic && first.underline == second.underline;
    }

    std::vector<TextParagraph> paragraphs_;
    bool fresh_ = true;
    bool ended_ = false;
};

}  // namespace

// Left whole although it is long: the tag's attributes applied to its format as a function of its own (tried) made the
// compiler lay this function out differently, so it is not a pure rewrite
std::vector<TextParagraph> parseHtmlText(const std::string& html, const TextFormat& defaultFormat,
                                         const StyleLookup& style) {
    Builder builder(defaultFormat);
    std::vector<TextFormat> stack{defaultFormat};
    std::vector<std::string> open;  // the tags whose formats are on the stack
    std::u32string pending;

    auto flush = [&]() {
        builder.text(pending, stack.back());
        pending.clear();
    };

    const std::u32string text = decodeUtf8(html);
    for (size_t i = 0; i < text.size();) {
        const char32_t character = text[i];
        if (character == U'<') {
            const size_t end = text.find(U'>', i);
            if (end == std::u32string::npos) break;

            std::string body;
            for (size_t k = i + 1; k < end; k++) {
                body += char(text[k] < kFirstNonAscii ? text[k] : '?');
            }

            i = end + 1;

            const Tag tag = parseTag(body);
            flush();
            if (tag.closing) {
                // pop to the matching open tag
                for (size_t k = open.size(); k-- > 0;) {
                    if (open[k] == tag.name) {
                        open.resize(k);
                        stack.resize(k + 1);
                        break;
                    }
                }

                if (tag.name == "p") builder.endParagraph();

                continue;
            }

            if (tag.name == "br" || tag.name == "sbr") {
                builder.breakLine(stack.back());
                continue;
            }

            TextFormat format = stack.back();

            // 0xB1B770: element style, then a span class via 0xB1B230 (a dot-prefixed selector).
            if (style) {
                style(tag.name, format);
                if (const std::string* name = tag.attribute("class")) style("." + *name, format);
            }

            if (tag.name == "font") {
                if (auto face = tag.attribute("face")) format.font = *face;

                if (auto size = tag.attribute("size")) {
                    if (!size->empty() && (size->front() == '+' || size->front() == '-'))
                        format.size += std::strtof(size->c_str(), nullptr);
                    else
                        format.size = std::strtof(size->c_str(), nullptr);
                }

                if (auto color = tag.attribute("color")) format.color = parseColor(*color, format.color);
                if (auto spacing = tag.attribute("letterspacing")) {
                    format.letterSpacing = std::strtof(spacing->c_str(), nullptr);
                }

                if (auto kerning = tag.attribute("kerning")) format.kerning = std::atoi(kerning->c_str()) != 0;
            } else if (tag.name == "b") {
                format.bold = true;
            } else if (tag.name == "i") {
                format.italic = true;
            } else if (tag.name == "u") {
                format.underline = true;
            } else if (tag.name == "textformat") {
                if (auto leading = tag.attribute("leading")) format.leading = std::strtof(leading->c_str(), nullptr);
                if (auto indent = tag.attribute("indent")) format.indent = std::strtof(indent->c_str(), nullptr);
                if (auto leftMargin = tag.attribute("leftmargin")) {
                    format.leftMargin = std::strtof(leftMargin->c_str(), nullptr);
                }

                if (auto rightMargin = tag.attribute("rightmargin")) {
                    format.rightMargin = std::strtof(rightMargin->c_str(), nullptr);
                }
            } else if (tag.name == "p") {
                if (auto align = tag.attribute("align")) {
                    const std::string alignName = lower(*align);
                    if (alignName == "right")
                        format.align = EditTextDef::kRight;
                    else if (alignName == "center")
                        format.align = EditTextDef::kCenter;
                    else if (alignName == "justify")
                        format.align = EditTextDef::kJustify;
                    else
                        format.align = EditTextDef::kLeft;
                }

                builder.startParagraph(format);
            }

            open.push_back(tag.name);
            stack.push_back(format);
            continue;
        }

        if (character == U'&') {
            const size_t end = text.find(U';', i);
            if (end != std::u32string::npos && end - i <= kMaxEntityLength) {
                std::string name;
                for (size_t k = i + 1; k < end; k++) {
                    name += char(text[k] < kFirstNonAscii ? text[k] : '?');
                }

                if (char32_t decoded = entity(name)) {
                    pending += decoded;
                    i = end + 1;
                    continue;
                }
            }
        }

        if (character == U'\r' || character == U'\n') {
            flush();
            builder.breakLine(stack.back());
            i += (character == U'\r' && i + 1 < text.size() && text[i + 1] == U'\n') ? 2 : 1;
            continue;
        }

        pending += character;
        i++;
    }

    flush();

    return builder.take();
}

std::vector<TextParagraph> plainText(const std::string& text, const TextFormat& defaultFormat) {
    std::vector<TextParagraph> paragraphs(1, TextParagraph{{}, defaultFormat});
    std::u32string currentText;
    const std::u32string decoded = decodeUtf8(text);

    for (size_t i = 0; i < decoded.size(); i++) {
        if (decoded[i] == U'\r' || decoded[i] == U'\n') {
            if (!currentText.empty()) paragraphs.back().runs.push_back({currentText, defaultFormat});

            currentText.clear();
            paragraphs.push_back(TextParagraph{{}, defaultFormat});
            if (decoded[i] == U'\r' && i + 1 < decoded.size() && decoded[i + 1] == U'\n') i++;

            continue;
        }

        currentText += decoded[i];
    }

    if (!currentText.empty()) paragraphs.back().runs.push_back({currentText, defaultFormat});

    return paragraphs;
}

}  // namespace LyN::FIRe
