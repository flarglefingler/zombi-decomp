#include "FIRe/HtmlText.h"

#include <cctype>
#include <cstdlib>

namespace LyN::FIRe {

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
