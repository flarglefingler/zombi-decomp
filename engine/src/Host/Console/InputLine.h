#pragma once

#include <string>
#include <vector>

#include "Gear/Types.h"

// InputLine (header): the developer console's line being typed (ZD_CONSOLE, docs/after-finishing/dev-console.md): its
// text, a caret that always stands at a character's start (UTF-8: a byte offset), and the history of the lines run,
// kept in memory for the run (no file: the console writes nothing). Ours; the game has no text entry.
namespace Host::Console {

class InputLine {
public:
    const std::string& text() const { return text_; }
    size_t caret() const { return caret_; }

    void set(const std::string& text);
    void clear() { set(""); }

    // Typed characters (UTF-8) at the caret; control characters are dropped
    void insert(const std::string& utf8);
    void backspace();
    void erase();  // the character after the caret
    void left();
    void right();
    void home() { caret_ = 0; }
    void end() { caret_ = text_.size(); }

    // Up and Down: the older and newer lines run (what was being typed comes back after the newest)
    void older();
    void newer();

    // A line run: into the history, unless it repeats the last one or is empty
    void remember(const std::string& line);

private:
    std::string text_;
    size_t caret_ = 0;
    std::vector<std::string> history_;
    size_t browse_ = 0;  // history_.size() while not browsing
    std::string draft_;  // what was being typed before browsing
};

}  // namespace Host::Console
