#include "FIRe/TextLines.h"

#include <algorithm>
#include <cmath>
#include <cctype>
#include <cstdlib>

#include "FIRe/Swf/EditText.h"
#include "FIRe/TextLayout.h"

// TextLines (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   TextLines.cpp                     (no class of its own)
//   HtmlText.cpp                      (no class of its own)

namespace LyN::FIRe {

namespace {

i32 twips(f32 px) { return i32(std::lround(px * 20.0f)); }

bool isNewline(char32_t c) { return c == 10 || c == 13; }
bool isBlank(char32_t c) { return c == 0x20 || c == 0xa0; }

// Two characters share a format record when everything a record holds is equal (FIRe's records are
// kept once each: the runs of 0xB11930 are the characters with the same format index)
bool sameFormat(const TextChar& a, const TextChar& b) {
    if (a.format == b.format) return true;
    const TextFormat &x = *a.format, &y = *b.format;
    return x.font == y.font && a.sizeTw == b.sizeTw && x.color.r == y.color.r && x.color.g == y.color.g &&
           x.color.b == y.color.b && x.color.a == y.color.a && a.spacingTw == b.spacingTw && x.kerning == y.kerning &&
           x.bold == y.bold && x.italic == y.italic && x.underline == y.underline;
}

bool isTab(const TextChar& c, const TextBox& box) { return c.code == 9 && !box.password; }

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
    size_t n = line.chars.size();

    if (n && isNewline(line.chars.back().code)) n--;
    const i32 indent = indentOf(line, previous), leftMargin = twips(line.paragraph->leftMargin);
    i32 start = box.left + std::max(0, indent + leftMargin);
    if (box.right <= start) start = box.right;
    i64 pen = start;
    size_t i = from;
    while (i < n && i < to) {
        const TextChar& c = line.chars[i];
        if (isTab(c, box)) {
            const i32 interval = tabInterval(c.font, c.sizeTw);
            if (interval != 0) pen = ((pen + interval) / interval) * interval;
            i++;
            continue;
        }

        size_t j = i;
        while (j < n && j < to && !isTab(line.chars[j], box) && sameFormat(line.chars[j], c)) j++;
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
bool wrapLine(std::vector<TextLine>& lines, size_t index, const TextBox& box, i32 averageWidth) {
    const i32 n = i32(lines[index].chars.size());
    if (n < 1) return false;
    const TextFormat& paragraph = *lines[index].paragraph;
    const TextLine& line = lines[index];

    const i32 rightMargin = twips(paragraph.rightMargin), leftMargin = twips(paragraph.leftMargin);
    i32 limit = box.right - rightMargin;
    if (limit < box.left) limit = box.left;
    i32 startX = box.right;
    if (box.left + leftMargin < startX) startX = box.left + leftMargin;
    if (limit < startX) limit = startX;

    i32 newline = n - 1;  // local_28: the line's last place, before its first newline
    for (i32 i = 0; i < n; i++)
        if (isNewline(line.chars[i].code)) {
            newline = i;
            break;
        }
    i32 estimate = newline;
    if (averageWidth > 0) {
        estimate = (limit - startX) / averageWidth;
        if (estimate == 0)
            estimate = newline;
        else if (estimate - 1 != 0)
            estimate = estimate - 1;
        if (n <= estimate || newline < estimate) estimate = newline;
    }

    // the first look for a break, back from the estimate (0xB50840)
    i32 j = estimate;
    bool found = false;
    for (i32 k = estimate; k >= 0; k--)
        if (breakFirstSearch(line.chars[k].code, after(line, k))) {
            found = true;
            j = k;
            break;
        }
    if (!found) j = estimate;

    const bool complex = box.complexBreaks;
    auto relative = [&](i32 a, i32 b) { return i64(measure(lines, index, box, size_t(a), size_t(b), true)); };
    i64 width = measure(lines, index, box, 0, size_t(std::min(j + 1, n)), false);
    i32 lineEnd = 0;  // local_28: the last character on the line

    if (width > limit) {
        if (found) {
            // back through the breaks until the text up to one fits
            while (width > limit && j - 1 >= 0) {
                i32 k = j - 1;
                bool ok = false;
                for (; k >= 0; k--)
                    if (breakBetween(line.chars[k].code, after(line, k), complex)) {
                        ok = true;
                        break;
                    }
                if (!ok) break;
                width -= relative(k + 1, std::min(j + 1, n));
                j = k;
            }
        }

        // then character by character
        while (width > limit && j >= 1) {
            width -= relative(j, std::min(j + 1, n));
            j--;
        }

        lineEnd = j;
    } else {
        // forward through the breaks while the text up to one still fits
        bool forward = false;
        i32 current = j;
        for (;;) {
            j = current;
            auto remainderFits = [&]() {
                return j < newline && relative(j + 1, std::min(newline + 1, n)) + width < limit;
            };

            if (limit <= width) {
                lineEnd = (!forward && remainderFits()) ? newline : j;
                break;
            }

            i32 k = j + 1;
            bool none = newline < k;
            if (!none)
                for (;;) {
                    if (breakBetween(line.chars[k].code, after(line, k), complex)) break;
                    k++;
                    if (newline < k) {
                        none = true;
                        break;
                    }
                }
            if (none) {
                lineEnd = remainderFits() ? newline : j;
                break;
            }

            forward = true;
            width += relative(j + 1, std::min(k + 1, n));
            current = k;
            if (!(width <= limit)) {
                lineEnd = j;
                break;
            }
        }
    }

    // the spaces after the break stay, and one newline
    i32 keep = lineEnd;
    for (i32 i = keep + 1; i < n; i++) {
        const char32_t c = line.chars[keep + 1].code;
        if (isNewline(c)) {
            keep++;
            break;
        }

        if (!isBlank(c)) break;
        keep++;
    }

    keep++;
    if (keep < 0 || n <= keep) return false;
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
    const i32 scaled = (product + ((product >> 31) & 0x3ff)) >> 10;
    return i32(f64(scaled) / 20.0);
}

i32 formatDescent(const Font* font, i32 sizeTw) {
    if (!font) return 0;
    const i32 product = i32(font->descent()) * sizeTw;
    const i32 scaled = (product + ((product >> 31) & 0x3ff)) >> 10;
    return i32(f64(scaled) / 20.0);
}

i32 tabInterval(const Font* font, i32 sizeTw) {
    if (!font) return 0;
    return ((formatAscent(font, sizeTw) + formatDescent(font, sizeTw)) >> 1) * 4;
}

i32 runWidth(const TextChar* chars, size_t count) {
    i32 total = 0;
    for (size_t i = 0; i < count; i++) {
        const TextChar& c = chars[i];
        if (!c.glyph) continue;  // [I] a character the font lacks takes no room
        i32 advance = c.advance;
        if (i != count - 1) advance += c.spacingTw;
        total += advance & 0xffff;
    }

    return total;
}

void breakLines(std::vector<TextLine>& lines, const TextBox& box) {
    if (!box.wordWrap) return;

    // the estimate's average character width (0xB19EE0): the unbroken text's width over its
    // characters, taken from the first line the breaker is given [I: the exe's text is one record,
    // the paragraphs' widths summed here]
    i64 totalWidth = 0, totalChars = 0;
    for (size_t i = 0; i < lines.size(); i++) {
        totalWidth += measure(lines, i, box, 0, lines[i].chars.size(), true);
        totalChars += i64(lines[i].chars.size());
    }

    const i32 average = totalChars > 0 ? i32(totalWidth / totalChars) : 0;
    for (size_t i = 0; i < lines.size(); i++) wrapLine(lines, i, box, average);
}

LineMetrics lineMetrics(const TextLine& line, const LineMetrics& empty) {
    LineMetrics m;
    if (line.chars.empty()) {
        m = empty;
    } else {
        i32 leading = 0;
        const TextChar* previous = nullptr;
        for (const TextChar& c : line.chars) {
            if (!previous || !sameFormat(*previous, c)) {
                m.ascent = std::max(m.ascent, formatAscent(c.font, c.sizeTw));
                m.descent = std::max(m.descent, formatDescent(c.font, c.sizeTw));
                leading = twips(c.format->leading);
            }

            previous = &c;
        }

        m.leading = leading;
    }

    if (m.leading == 0) m.leading = twips(line.paragraph->leading);
    return m;
}

PlacedLine placeLine(const TextLine& line, const TextLine* previous, const TextBox& box) {
    PlacedLine out;
    const TextFormat& paragraph = *line.paragraph;
    const i32 indent = indentOf(line, previous), leftMargin = twips(paragraph.leftMargin),
              rightMargin = twips(paragraph.rightMargin);

    // the characters to the line's end less its trailing blanks and newlines, one at least
    size_t count = line.chars.size();
    while (count > 1 && (isBlank(line.chars[count - 1].code) || isNewline(line.chars[count - 1].code))) count--;

    // the runs: a tab alone, else the characters of one format (0xB11930); a tab moves the pen
    // from the box's left and the line's margin and indent to its next stop
    i64 pen = std::min<i64>(box.right, i64(box.left) + leftMargin + indent);
    i32 total = 0;
    for (size_t i = 0; i < count;) {
        LineRun run;
        run.first = i;
        const TextChar& c = line.chars[i];
        if (isTab(c, box)) {
            const i32 interval = tabInterval(c.font, c.sizeTw);
            i64 next = pen;
            if (interval != 0) next = ((pen + interval) / interval) * interval;
            run.tab = true;
            run.count = 1;
            run.width = i32(next - pen);
            pen = next;
            i++;
        } else {
            size_t j = i;
            while (j < count && !isTab(line.chars[j], box) && sameFormat(line.chars[j], c)) j++;
            run.count = j - i;
            run.width = runWidth(&line.chars[i], run.count);
            pen += run.width;
            i = j;
        }

        total += run.width;
        out.runs.push_back(run);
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
    i32 x = start + offset;
    out.start = x;
    for (LineRun& run : out.runs) {
        run.x = x;
        x += run.width;
    }

    out.end = x;
    return out;
}

std::u32string decodeUtf8(const std::string& s) {
    std::u32string out;
    for (size_t i = 0; i < s.size();) {
        const u8 c = u8(s[i]);
        u32 cp = c;
        size_t n = 1;

        if (c >= 0xF0 && i + 3 < s.size()) {
            cp = (c & 0x07) << 18 | (u8(s[i + 1]) & 0x3F) << 12 | (u8(s[i + 2]) & 0x3F) << 6 | (u8(s[i + 3]) & 0x3F);
            n = 4;
        } else if (c >= 0xE0 && i + 2 < s.size()) {
            cp = (c & 0x0F) << 12 | (u8(s[i + 1]) & 0x3F) << 6 | (u8(s[i + 2]) & 0x3F);
            n = 3;
        } else if (c >= 0xC0 && i + 1 < s.size()) {
            cp = (c & 0x1F) << 6 | (u8(s[i + 1]) & 0x3F);
            n = 2;
        }

        out += char32_t(cp);
        i += n;
    }

    return out;
}

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower(u8(c)));
    return s;
}

struct Tag {
    std::string name;  // lower case, without the '/'
    bool closing = false;
    std::vector<std::pair<std::string, std::string>> attributes;  // lower-case names

    const std::string* attribute(const char* n) const {
        for (const auto& [k, v] : attributes)
            if (k == n) return &v;
        return nullptr;
    }
};

Tag parseTag(const std::string& body) {
    Tag t;
    size_t i = 0;
    while (i < body.size() && std::isspace(u8(body[i]))) i++;
    if (i < body.size() && body[i] == '/') {
        t.closing = true;
        i++;
    }

    const size_t nameStart = i;
    while (i < body.size() && !std::isspace(u8(body[i])) && body[i] != '/') i++;
    t.name = lower(body.substr(nameStart, i - nameStart));
    while (i < body.size()) {
        while (i < body.size() && (std::isspace(u8(body[i])) || body[i] == '/')) i++;
        const size_t keyStart = i;
        while (i < body.size() && body[i] != '=' && !std::isspace(u8(body[i]))) i++;
        std::string key = lower(body.substr(keyStart, i - keyStart));
        while (i < body.size() && std::isspace(u8(body[i]))) i++;
        std::string value;
        if (i < body.size() && body[i] == '=') {
            i++;
            while (i < body.size() && std::isspace(u8(body[i]))) i++;
            if (i < body.size() && (body[i] == '"' || body[i] == '\'')) {
                const char q = body[i++];
                const size_t vStart = i;
                while (i < body.size() && body[i] != q) i++;
                value = body.substr(vStart, i - vStart);
                i++;
            } else {
                const size_t vStart = i;
                while (i < body.size() && !std::isspace(u8(body[i]))) i++;
                value = body.substr(vStart, i - vStart);
            }
        }

        if (!key.empty()) t.attributes.push_back({std::move(key), std::move(value)});
    }

    return t;
}

// An entity's character ("lt" -> '<'), 0 if unknown
char32_t entity(const std::string& name) {
    if (name == "lt") return U'<';
    if (name == "gt") return U'>';
    if (name == "amp") return U'&';
    if (name == "quot") return U'"';
    if (name == "apos") return U'\'';
    if (name == "nbsp") return U' ';
    if (name.size() > 1 && name[0] == '#') {
        if (name[1] == 'x' || name[1] == 'X') return char32_t(std::strtoul(name.c_str() + 2, nullptr, 16));
        return char32_t(std::strtoul(name.c_str() + 1, nullptr, 10));
    }

    return 0;
}

Rgba parseColor(const std::string& s, Rgba keep) {
    if (s.size() < 2 || s[0] != '#') return keep;
    const u32 v = u32(std::strtoul(s.c_str() + 1, nullptr, 16));
    return Rgba{u8(v >> 16), u8(v >> 8), u8(v), keep.a};
}

class Builder {
public:
    explicit Builder(const TextFormat& f) {
        paragraphs_.push_back({{}, f});
        fresh_ = true;
    }

    // A new paragraph unless the current one is fresh (nothing in it and not ended)
    void startParagraph(const TextFormat& f) {
        if (fresh_) {
            paragraphs_.back().format = f;
        } else {
            paragraphs_.push_back({{}, f});
        }

        fresh_ = true;
        ended_ = false;
    }

    void breakLine(const TextFormat& f) {
        paragraphs_.push_back({{}, f});
        fresh_ = false;  // a <br> line exists even when it stays empty
        ended_ = false;
    }

    void endParagraph() { ended_ = true; }
    void text(const std::u32string& s, const TextFormat& f) {
        if (s.empty()) return;
        if (ended_) startParagraph(paragraphs_.back().format);
        TextParagraph& p = paragraphs_.back();
        if (!p.runs.empty() && sameFormat(p.runs.back().format, f))
            p.runs.back().text += s;
        else
            p.runs.push_back({s, f});
        fresh_ = false;
    }

    std::vector<TextParagraph> take() { return std::move(paragraphs_); }

private:
    static bool sameFormat(const TextFormat& a, const TextFormat& b) {
        return a.font == b.font && a.size == b.size && a.color.r == b.color.r && a.color.g == b.color.g &&
               a.color.b == b.color.b && a.color.a == b.color.a && a.letterSpacing == b.letterSpacing &&
               a.kerning == b.kerning && a.bold == b.bold && a.italic == b.italic && a.underline == b.underline;
    }

    std::vector<TextParagraph> paragraphs_;
    bool fresh_ = true;
    bool ended_ = false;
};

}  // namespace

std::vector<TextParagraph> parseHtmlText(const std::string& html, const TextFormat& defaultFormat,
                                         const StyleLookup& style) {
    Builder b(defaultFormat);
    std::vector<TextFormat> stack{defaultFormat};
    std::vector<std::string> open;  // the tags whose formats are on the stack
    std::u32string pending;

    auto flush = [&]() {
        b.text(pending, stack.back());
        pending.clear();
    };

    const std::u32string text = decodeUtf8(html);
    for (size_t i = 0; i < text.size();) {
        const char32_t c = text[i];
        if (c == U'<') {
            const size_t end = text.find(U'>', i);
            if (end == std::u32string::npos) break;
            std::string body;
            for (size_t k = i + 1; k < end; k++) body += char(text[k] < 0x80 ? text[k] : '?');
            i = end + 1;
            const Tag t = parseTag(body);
            flush();
            if (t.closing) {
                // pop to the matching open tag
                for (size_t k = open.size(); k-- > 0;) {
                    if (open[k] == t.name) {
                        open.resize(k);
                        stack.resize(k + 1);
                        break;
                    }
                }

                if (t.name == "p") b.endParagraph();
                continue;
            }

            if (t.name == "br" || t.name == "sbr") {
                b.breakLine(stack.back());
                continue;
            }

            TextFormat f = stack.back();

            // 0xB1B770: element style, then a span class via 0xB1B230 (a dot-prefixed selector).
            if (style) {
                style(t.name, f);
                if (const std::string* name = t.attribute("class")) style("." + *name, f);
            }

            if (t.name == "font") {
                if (auto v = t.attribute("face")) f.font = *v;
                if (auto v = t.attribute("size")) {
                    if (!v->empty() && (v->front() == '+' || v->front() == '-'))
                        f.size += std::strtof(v->c_str(), nullptr);
                    else
                        f.size = std::strtof(v->c_str(), nullptr);
                }

                if (auto v = t.attribute("color")) f.color = parseColor(*v, f.color);
                if (auto v = t.attribute("letterspacing")) f.letterSpacing = std::strtof(v->c_str(), nullptr);
                if (auto v = t.attribute("kerning")) f.kerning = std::atoi(v->c_str()) != 0;
            } else if (t.name == "b") {
                f.bold = true;
            } else if (t.name == "i") {
                f.italic = true;
            } else if (t.name == "u") {
                f.underline = true;
            } else if (t.name == "textformat") {
                if (auto v = t.attribute("leading")) f.leading = std::strtof(v->c_str(), nullptr);
                if (auto v = t.attribute("indent")) f.indent = std::strtof(v->c_str(), nullptr);
                if (auto v = t.attribute("leftmargin")) f.leftMargin = std::strtof(v->c_str(), nullptr);
                if (auto v = t.attribute("rightmargin")) f.rightMargin = std::strtof(v->c_str(), nullptr);
            } else if (t.name == "p") {
                if (auto v = t.attribute("align")) {
                    const std::string a = lower(*v);
                    f.align = a == "right" ? 1 : a == "center" ? 2 : a == "justify" ? 3 : 0;
                }

                b.startParagraph(f);
            }

            open.push_back(t.name);
            stack.push_back(f);
            continue;
        }

        if (c == U'&') {
            const size_t end = text.find(U';', i);
            if (end != std::u32string::npos && end - i <= 10) {
                std::string name;
                for (size_t k = i + 1; k < end; k++) name += char(text[k] < 0x80 ? text[k] : '?');
                if (char32_t e = entity(name)) {
                    pending += e;
                    i = end + 1;
                    continue;
                }
            }
        }

        if (c == U'\r' || c == U'\n') {
            flush();
            b.breakLine(stack.back());
            i += (c == U'\r' && i + 1 < text.size() && text[i + 1] == U'\n') ? 2 : 1;
            continue;
        }

        pending += c;
        i++;
    }

    flush();
    return b.take();
}

std::vector<TextParagraph> plainText(const std::string& text, const TextFormat& defaultFormat) {
    std::vector<TextParagraph> out(1, TextParagraph{{}, defaultFormat});
    std::u32string cur;
    const std::u32string t = decodeUtf8(text);

    for (size_t i = 0; i < t.size(); i++) {
        if (t[i] == U'\r' || t[i] == U'\n') {
            if (!cur.empty()) out.back().runs.push_back({cur, defaultFormat});
            cur.clear();
            out.push_back(TextParagraph{{}, defaultFormat});
            if (t[i] == U'\r' && i + 1 < t.size() && t[i + 1] == U'\n') i++;

            continue;
        }

        cur += t[i];
    }

    if (!cur.empty()) out.back().runs.push_back({cur, defaultFormat});
    return out;
}

}  // namespace LyN::FIRe
