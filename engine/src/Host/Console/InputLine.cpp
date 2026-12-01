// InputLine (source): the developer console's line editing and history (InputLine.h). Ours.
#include "Console/InputLine.h"

namespace Host::Console {

namespace {

// A UTF-8 continuation byte is 10xxxxxx: the caret never stops on one
constexpr unsigned kContinuationMask = 0xC0;
constexpr unsigned kContinuationMarker = 0x80;

// The first control character after the printable ones, and DEL
constexpr unsigned char kFirstPrintable = 0x20;
constexpr unsigned char kDelete = 0x7F;

bool continuation(char byte) { return (unsigned(u8(byte)) & kContinuationMask) == kContinuationMarker; }

}  // namespace

void InputLine::set(const std::string& text) {
    text_ = text;
    caret_ = text_.size();
}

void InputLine::insert(const std::string& utf8) {
    std::string clean;
    for (char byte : utf8)
        if (u8(byte) >= kFirstPrintable && u8(byte) != kDelete) clean += byte;
    text_.insert(caret_, clean);
    caret_ += clean.size();
    browse_ = history_.size();
}

void InputLine::backspace() {
    if (caret_ == 0) return;
    size_t start = caret_ - 1;
    while (start > 0 && continuation(text_[start])) --start;
    text_.erase(start, caret_ - start);
    caret_ = start;
}

void InputLine::erase() {
    if (caret_ >= text_.size()) return;
    size_t end = caret_ + 1;
    while (end < text_.size() && continuation(text_[end])) ++end;
    text_.erase(caret_, end - caret_);
}

void InputLine::left() {
    if (caret_ == 0) return;
    --caret_;
    while (caret_ > 0 && continuation(text_[caret_])) --caret_;
}

void InputLine::right() {
    if (caret_ >= text_.size()) return;
    ++caret_;
    while (caret_ < text_.size() && continuation(text_[caret_])) ++caret_;
}

void InputLine::older() {
    if (history_.empty() || browse_ == 0) return;
    if (browse_ == history_.size()) draft_ = text_;
    set(history_[--browse_]);
}

void InputLine::newer() {
    if (browse_ >= history_.size()) return;
    ++browse_;
    set(browse_ == history_.size() ? draft_ : history_[browse_]);
}

void InputLine::remember(const std::string& line) {
    if (!line.empty() && (history_.empty() || history_.back() != line)) history_.push_back(line);
    browse_ = history_.size();
    draft_.clear();
}

}  // namespace Host::Console
