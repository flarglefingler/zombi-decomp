#include "Rabbids/UserInterface/Hud/hud_subtitle.h"

#include <string>

#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/Interfaces.h"

namespace Rabbids {

namespace {
constexpr u32 kVideoPlayer = 9;  // HUD_VIDEO (docs/formats/fire.md 2.3)

void videoEvent(const char* name, const std::string& a, const std::string& b, const std::string* c = nullptr) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[3] = {a.c_str(), b.c_str(), c ? c->c_str() : nullptr};
    g_FIRe_FIRe_Interface->eventCall(kVideoPlayer, name, c ? 3 : 2, argv);
}

// The UTF-8 text's characters from `first`, at most `count` of them (the wide string's 0x102FDC20 with
// L"%ls" into 0xFF). [I] A character is a code point here where the original counts UTF-16 units
std::string piece(const std::string& text, size_t first, size_t count, size_t& next) {
    size_t i = 0, chars = 0;
    while (i < text.size() && chars < first) {
        i++;
        while (i < text.size() && (u8(text[i]) & 0xC0) == 0x80) i++;
        chars++;
    }

    size_t j = i, taken = 0;
    while (j < text.size() && taken < count) {
        j++;
        while (j < text.size() && (u8(text[j]) & 0xC0) == 0x80) j++;
        taken++;
    }

    next = first + taken;
    return text.substr(i, j - i);
}

size_t characters(const std::string& text) {
    size_t n = 0;
    for (char c : text) n += (u8(c) & 0xC0) != 0x80;
    return n;
}
}  // namespace

void hudSubtitle(bool show, const char* text, f32 duration) {
    // 0x1012ED30
    const std::string flag = formatW(8, 7, "%d", show ? 1 : 0);
    videoEvent("pushSubtitleTextEvent", "0", "");
    if (text) {
        const std::string t = text;

        // (each round's test reads the text's length again: pieces of 0xFE while the start is below it)
        for (size_t first = 0; first < characters(t);) {
            size_t next = 0;
            const std::string p = piece(t, first, 0xFE, next);
            videoEvent("pushSubtitleTextEvent", flag, p);
            first += 0xFE;
        }
    }

    const std::string ms = formatW(0x40, 0x3F, "%f", f64(duration * 1000.0f));  // (the float 0x1032BC00)
    const i32 language = g_TeXTs_DialogSDK_Interface ? g_TeXTs_DialogSDK_Interface->textLanguageGet() : 0;
    const std::string japanese = formatW(8, 7, "%d", language == 0x1A ? 1 : 0);

    videoEvent("displaySubtitleEvent", flag, ms, &japanese);
}

}  // namespace Rabbids
