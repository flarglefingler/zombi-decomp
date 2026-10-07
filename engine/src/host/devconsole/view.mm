#include "devconsole/view.h"

#import <AppKit/AppKit.h>

#include <algorithm>
#include <cmath>

namespace devconsole {

namespace {

// Windows virtual keys (platform::KeyPress::vk)
enum : u8 {
    kBack = 0x08, kTab = 0x09, kReturn = 0x0D, kEscape = 0x1B, kPageUp = 0x21, kPageDown = 0x22, kEnd = 0x23, kHome = 0x24,
    kLeft = 0x25, kUp = 0x26, kRight = 0x27, kDown = 0x28, kDelete = 0x2E, kGrave = 0xC0
};

constexpr f32 kSlideSeconds = 0.12f;

Color colorOf(Level level) {
    switch (level) {
        case Level::Info: return {225, 225, 225, 255};
        case Level::Warn: return {255, 200, 90, 255};
        case Level::Error: return {255, 105, 95, 255};
        case Level::Echo: return {140, 195, 255, 255};
        case Level::Help: return {165, 165, 165, 255};
    }
    return {};
}

// Typed or pasted text without what isn't printable: control characters, and the private-use code
// points AppKit gives the arrow and function keys (U+F700..U+F8FF)
std::string printable(const char* utf8) {
    const std::string s = utf8;
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const size_t start = i;
        const unsigned char c = u8(s[i]);
        const size_t n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        i = std::min(s.size(), i + n);
        if (c < 0x20 || c == 0x7F) continue;
        if (n == 3 && c == 0xEF && start + 1 < s.size() && u8(s[start + 1]) >= 0x9C && u8(s[start + 1]) <= 0xA3) continue;
        out.append(s, start, i - start);
    }
    return out;
}

bool isToggle(const platform::KeyPress& k) {
    if (k.command || k.control || k.option) return false;
    const std::string text = k.text, plain = k.plain;
    return text == "`" || text == "~" || plain == "`" || plain == "~" || (k.vk == kGrave && text.empty());
}

std::string lowerCopy(std::string s) { return lower(std::move(s)); }

}  // namespace

View::View(Console& console, bool live) : console_(console), live_(live) {
    zd_ConVar open = bindBool("con_open", &open_, "The console's window: 1 open, 0 closed (` or ~ toggles it)");
    open.flags = kNotKept;
    open.set = [this](const std::string& v) { setOpen(v == "1"); };
    console_.registry().add(open);
    console_.registry().add(bindFloat("con_height", &height_, "The console's share of the frame's height", 0.4f, 0.1f, 1.0f));
    console_.registry().add(bindFloat("con_font", &font_, "The console's and the overlay's font size, in points", 13, 6, 48));
    if (live_) {
        const std::string dir = configDir();
        if (!dir.empty()) input_.useHistoryFile(dir + "/console_history.txt");
    }
}

f32 View::pixelScale() const {
    if (!live_) return 1;
    NSWindow* window = NSApp.windows.firstObject;
    return f32(window ? window.backingScaleFactor : NSScreen.mainScreen.backingScaleFactor);
}

void View::setOpen(bool open) {
    open_ = open;
    if (!live_) slide_ = open ? 1.0f : 0.0f;  // offscreen: no slide
    blink_ = 0;
    if (!open) composition_.clear();
}

void View::update(f32 dt, f32 wheel) {
    const f32 step = kSlideSeconds > 0 ? dt / kSlideSeconds : 1.0f;
    slide_ = open_ ? std::min(1.0f, slide_ + step) : std::max(0.0f, slide_ - step);
    blink_ += dt;
    if (open_ && wheel != 0) scroll_ = std::max(0, scroll_ + i32(std::lround(wheel / 2.0f)));
}

bool View::keyPress(const platform::KeyPress& k) {
    if (isToggle(k)) {
        if (!k.repeat) setOpen(!open_);
        return true;
    }
    if (!open_) return false;
    blink_ = 0;
    if (k.command) {
        const std::string key = lowerCopy(k.plain);
        if (key == "v") {  // paste: lines become commands
            NSString* s = [NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString];
            std::string text = s ? s.UTF8String : "";
            std::replace(text.begin(), text.end(), '\n', ';');
            input_.insert(printable(text.c_str()));
        } else if (key == "c") {  // copy: the input line, or with Shift the scrollback
            std::string text;
            if (k.shift)
                for (const Line& l : console_.lines()) text += l.text + "\n";
            else
                text = input_.text();
            [NSPasteboard.generalPasteboard clearContents];
            [NSPasteboard.generalPasteboard setString:@(text.c_str()) ?: @"" forType:NSPasteboardTypeString];
        } else if (k.vk == kBack) {
            input_.clear();
        } else if (k.vk == kUp || k.vk == kHome) {
            scroll_ = 1 << 30;  // the top (clamped when drawn)
        } else if (k.vk == kDown || k.vk == kEnd) {
            scroll_ = 0;
        }
        return true;
    }
    if (k.control) {
        const std::string key = lowerCopy(k.plain);
        if (key == "a") input_.home();
        else if (key == "e") input_.end();
        else if (key == "u") input_.clear();
        else if (key == "l") console_.clear();
        return true;
    }
    switch (k.vk) {
        case kEscape: setOpen(false); return true;
        case kReturn: submit(); return true;
        case kBack: input_.backspace(); return true;
        case kDelete: input_.erase(); return true;
        case kLeft: input_.left(); return true;
        case kRight: input_.right(); return true;
        case kHome: input_.home(); return true;
        case kEnd: input_.end(); return true;
        case kUp: input_.older(); return true;
        case kDown: input_.newer(); return true;
        case kTab: complete(); return true;
        case kPageUp: scroll_ += std::max(1, rows_ - 2); return true;
        case kPageDown: scroll_ = std::max(0, scroll_ - std::max(1, rows_ - 2)); return true;
        default: break;
    }
    return true;  // (what it types comes through textInput)
}

bool View::textInput(const char* utf8) {
    if (!open_) return false;
    blink_ = 0;
    input_.insert(printable(utf8));
    return true;
}

void View::submit() {
    const std::string line = input_.text();
    input_.remember(line);
    input_.clear();
    scroll_ = 0;
    console_.execute(line, true);
}

// Tab: the name being typed, or a command's argument (its own completions: map's level states,
// give's weapons; help, toggle and reset take names; a Bool variable 0 and 1). One candidate is
// completed with a space after it; several extend the word to what they share and are listed.
void View::complete() {
    const std::string head = input_.text().substr(0, input_.caret()), tail = input_.text().substr(input_.caret());
    bool open = false;
    const Words words = lastCommandWords(head, open);
    const std::string partial = open && !words.empty() ? words.back() : "";
    Registry& r = console_.registry();
    std::vector<std::string> candidates;
    bool names = false;
    if (words.empty() || (words.size() == 1 && open)) {
        candidates = r.complete(partial);
        names = true;
    } else if (const zd_ConCommand* c = r.command(words[0])) {
        if (c->complete) candidates = c->complete(partial);
        else if (c->name == "help" || c->name == "toggle" || c->name == "reset") candidates = r.complete(partial), names = true;
    } else if (const zd_ConVar* v = r.var(words[0]); v && v->type == zd_ConVar::Type::Bool) {
        for (const char* b : {"0", "1"})
            if (std::string(b).compare(0, partial.size(), partial) == 0) candidates.push_back(b);
    }
    if (candidates.empty()) return;
    std::string common = candidates[0];
    for (const std::string& c : candidates) {
        size_t n = 0;
        while (n < common.size() && n < c.size() && std::tolower(u8(common[n])) == std::tolower(u8(c[n]))) n++;
        common.resize(n);
    }
    if (candidates.size() == 1) common += ' ';
    const std::string newHead = common.size() >= partial.size() ? head.substr(0, head.size() - partial.size()) + common : head;
    input_.set(newHead + tail);
    input_.setCaret(newHead.size());
    if (candidates.size() == 1) return;
    console_.print(Level::Echo, "] " + head);
    const size_t shown = std::min<size_t>(candidates.size(), 60);
    for (size_t i = 0; i < shown; i++) {
        const zd_ConVar* v = names ? r.var(candidates[i]) : nullptr;
        console_.print(Level::Help, "  " + candidates[i] + (v ? " = \"" + v->get() + "\"" : ""));
    }
    if (shown < candidates.size()) console_.printf(Level::Help, "  ... and %zu more", candidates.size() - shown);
}

f32 View::draw(TextRenderer& text, u32 width, u32 height, f32 scale) {
    if (!visible()) return 0;
    const f32 w = f32(width), cw = text.charWidth(), lh = text.lineHeight();
    const f32 ease = 1.0f - (1.0f - slide_) * (1.0f - slide_);
    const f32 panelH = std::round(f32(height) * height_ * ease);
    const f32 pad = std::round(cw);
    text.rect(0, 0, w, panelH, {0, 0, 0, 200});
    text.rect(0, panelH - std::max(1.0f, scale), w, std::max(1.0f, scale), {110, 110, 110, 255});
    const f32 inputY = panelH - lh - std::round(pad * 0.5f);
    if (inputY < 0) return panelH;
    const size_t cols = size_t(std::max(4.0f, std::floor((w - 2 * pad) / cw)));

    // The input line, scrolled sideways to keep the caret in view
    text.text(pad, inputY, "]", colorOf(Level::Echo));
    const size_t inputCols = cols - 2;
    // (an input method's composition shown at the caret, underlined, the caret after it)
    const std::string& typed = input_.text();
    const std::string line = typed.substr(0, input_.caret()) + composition_ + typed.substr(input_.caret());
    const size_t compStart = TextRenderer::columns(typed.substr(0, input_.caret()));
    const size_t caretCol = compStart + TextRenderer::columns(composition_);
    const size_t first = caretCol >= inputCols ? caretCol - inputCols + 1 : 0;
    const f32 x0 = pad + 2 * cw;
    text.text(x0, inputY, line.substr(TextRenderer::byteOffset(line, first)), {255, 255, 255, 255}, inputCols);
    if (caretCol > compStart) {
        const size_t from = std::max(compStart, first);
        text.rect(x0 + f32(from - first) * cw, inputY + lh - std::round(lh * 0.1f), f32(caretCol - from) * cw,
                  std::max(1.0f, scale), {255, 255, 255, 230});
    }
    if (std::fmod(blink_, 1.0f) < 0.6f || !live_)
        text.rect(x0 + f32(caretCol - first) * cw, inputY, std::max(2.0f, std::round(cw * 0.15f)), lh - std::round(lh * 0.1f),
                  {255, 255, 255, 230});
    text.rect(pad, inputY - std::round(lh * 0.3f), w - 2 * pad, std::max(1.0f, scale), {70, 70, 70, 255});
    if (!corner_.empty()) {
        const size_t n = TextRenderer::columns(corner_);
        text.text(w - pad - f32(n) * cw, inputY - std::round(lh * 0.3f) - lh, corner_, {120, 120, 120, 255});
    }

    // The scrollback, newest at the bottom, long lines wrapped
    const std::deque<Line>& lines = console_.lines();
    if (scroll_ > 0 && console_.linesAdded() > seen_) scroll_ += i32(console_.linesAdded() - seen_);  // keep still
    seen_ = console_.linesAdded();
    const f32 bottom = inputY - std::round(lh * 0.5f);
    rows_ = std::max(1, i32(std::floor((bottom - pad * 0.5f) / lh)));
    struct Row {
        const Line* line;
        size_t from;  // its first column
    };
    std::vector<Row> rows;  // from the newest up
    const size_t want = size_t(rows_) + size_t(std::max(0, scroll_));
    for (auto it = lines.rbegin(); it != lines.rend() && rows.size() < want; ++it) {
        const size_t n = std::max<size_t>(1, (TextRenderer::columns(it->text) + cols - 1) / cols);
        for (size_t k = n; k-- > 0 && rows.size() < want;) rows.push_back({&*it, k * cols});
    }
    scroll_ = std::clamp(scroll_, 0, std::max(0, i32(rows.size()) - rows_));
    f32 y = bottom - lh;
    for (size_t i = size_t(scroll_); i < rows.size() && y > -lh; i++, y -= lh) {
        if (i == size_t(scroll_) && scroll_ > 0) {  // scrolled up: a marker where the newest would be
            std::string marks;
            for (size_t k = 0; k + 4 < cols; k += 8) marks += "^       ";
            text.text(pad, y, marks, {120, 120, 120, 255}, cols);
            continue;
        }
        const Row& row = rows[i];
        text.text(pad, y, row.line->text.substr(TextRenderer::byteOffset(row.line->text, row.from)), colorOf(row.line->level), cols);
    }
    return panelH;
}

}  // namespace devconsole
