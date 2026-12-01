// CommandLine (source): the developer console's reading of a typed line (CommandLine.h). Ours.
#include "Console/CommandLine.h"

namespace Host::Console {

std::vector<Words> parseCommands(const std::string& line) {
    std::vector<Words> commands;
    Words words;
    std::string word;
    bool quoted = false;
    bool inWord = false;

    const auto endWord = [&] {
        if (inWord) words.push_back(word);
        word.clear();
        inWord = false;
    };
    const auto endCommand = [&] {
        endWord();
        if (!words.empty()) commands.push_back(words);
        words.clear();
    };

    for (char character : line) {
        if (character == '"') {
            quoted = !quoted;
            inWord = true;  // (an empty "" is a word)
        } else if (quoted) {
            word += character;
        } else if (character == ';') {
            endCommand();
        } else if (character == ' ' || character == '\t') {
            endWord();
        } else {
            word += character;
            inWord = true;
        }
    }

    endCommand();
    return commands;
}

}  // namespace Host::Console
