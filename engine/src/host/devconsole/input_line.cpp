#include "devconsole/input_line.h"

#include <fstream>

namespace devconsole {

namespace {

constexpr size_t kHistoryLines = 500;

bool continuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

}  // namespace

void InputLine::set(const std::string& text) {
    text_ = text;
    caret_ = text_.size();
}

void InputLine::insert(const std::string& utf8) {
    text_.insert(caret_, utf8);
    caret_ += utf8.size();
}

void InputLine::backspace() {
    if (caret_ == 0) return;
    size_t from = caret_ - 1;
    while (from > 0 && continuation(text_[from])) from--;
    text_.erase(from, caret_ - from);
    caret_ = from;
}

void InputLine::erase() {
    if (caret_ >= text_.size()) return;
    size_t to = caret_ + 1;
    while (to < text_.size() && continuation(text_[to])) to++;
    text_.erase(caret_, to - caret_);
}

void InputLine::left() {
    if (caret_ == 0) return;
    caret_--;
    while (caret_ > 0 && continuation(text_[caret_])) caret_--;
}

void InputLine::right() {
    if (caret_ >= text_.size()) return;
    caret_++;
    while (caret_ < text_.size() && continuation(text_[caret_])) caret_++;
}

void InputLine::older() {
    if (history_.empty() || browse_ == 0) return;
    if (browse_ == history_.size()) draft_ = text_;
    set(history_[--browse_]);
}

void InputLine::newer() {
    if (browse_ >= history_.size()) return;
    browse_++;
    set(browse_ == history_.size() ? draft_ : history_[browse_]);
}

void InputLine::remember(const std::string& line) {
    if (!line.empty() && (history_.empty() || history_.back() != line)) {
        history_.push_back(line);
        if (history_.size() > kHistoryLines) history_.erase(history_.begin(), history_.end() - kHistoryLines);
        if (!file_.empty()) {
            std::ofstream out(file_, std::ios::trunc);
            for (const std::string& l : history_) out << l << '\n';
        }
    }
    browse_ = history_.size();
    draft_.clear();
}

void InputLine::useHistoryFile(const std::string& path) {
    file_ = path;
    history_.clear();
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line))
        if (!line.empty()) history_.push_back(line);
    browse_ = history_.size();
}

}  // namespace devconsole
