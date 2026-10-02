#pragma once

#include <algorithm>
#include <string>
#include <vector>

// The developer console's input line (docs/devconsole.md, The window): the text being typed, its
// caret (a byte offset, always at a character's start) and the history of what was run, kept in
// the config folder between runs.
namespace devconsole {

class InputLine {
public:
    const std::string& text() const { return text_; }
    size_t caret() const { return caret_; }
    void set(const std::string& text);
    void insert(const std::string& utf8);
    void backspace();
    void erase();  // the character after the caret
    void left();
    void right();
    void home() { caret_ = 0; }
    void end() { caret_ = text_.size(); }
    void setCaret(size_t byte) { caret_ = std::min(byte, text_.size()); }
    void clear() { set(""); }

    // Up and Down: the older and newer lines run (what was being typed comes back after the newest)
    void older();
    void newer();
    // A line run: into the history (not twice in a row), and saved when there's a file
    void remember(const std::string& line);
    // The file the history is read from now and saved to (the config folder's)
    void useHistoryFile(const std::string& path);

private:
    std::string text_;
    size_t caret_ = 0;
    std::vector<std::string> history_;
    size_t browse_ = 0;  // history_.size(): not browsing
    std::string draft_;  // what was being typed before browsing
    std::string file_;
};

}  // namespace devconsole
