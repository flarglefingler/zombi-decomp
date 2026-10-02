#include "devconsole/parser.h"

namespace devconsole {

namespace {

// Splits text into commands' words. `trailingOpen`: whether the text ends inside a word.
std::vector<Words> split(const std::string& text, bool* trailingOpen) {
    std::vector<Words> commands(1);
    std::string word;
    bool inWord = false, quoted = false;
    auto endWord = [&] {
        if (inWord) commands.back().push_back(word);
        word.clear();
        inWord = false;
    };
    auto endCommand = [&] {
        endWord();
        if (!commands.back().empty()) commands.emplace_back();
    };
    for (size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        if (quoted) {
            if (c == '"') quoted = false;  // the word may go on: a"b c"d is one word
            else if (c == '\n') {          // a quote never spans lines
                quoted = false;
                endCommand();
            } else word += c;
            continue;
        }
        if (c == '"') {
            quoted = inWord = true;
        } else if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') i++;
            endCommand();
        } else if (c == ';' || c == '\n' || c == '\r') {
            endCommand();
        } else if (c == ' ' || c == '\t') {
            endWord();
        } else {
            word += c;
            inWord = true;
        }
    }
    if (trailingOpen) *trailingOpen = inWord || quoted;
    endWord();
    if (commands.back().empty()) commands.pop_back();
    return commands;
}

}  // namespace

std::vector<Words> parseCommands(const std::string& text) { return split(text, nullptr); }

std::string joinWords(const Words& words) {
    std::string out;
    for (const std::string& w : words) {
        if (!out.empty()) out += ' ';
        const bool quote = w.empty() || w.find_first_of(" \t;\"/") != std::string::npos;
        if (quote) {
            out += '"';
            for (char c : w)
                if (c != '"') out += c;  // a quote can't be written inside one
            out += '"';
        } else {
            out += w;
        }
    }
    return out;
}

Words lastCommandWords(const std::string& line, bool& open) {
    open = false;
    // the last command: after the last ; outside quotes
    size_t start = 0;
    bool quoted = false;
    for (size_t i = 0; i < line.size(); i++) {
        if (line[i] == '"') quoted = !quoted;
        else if (line[i] == ';' && !quoted) start = i + 1;
    }
    std::vector<Words> commands = split(line.substr(start), &open);
    return commands.empty() ? Words{} : commands.back();
}

}  // namespace devconsole
