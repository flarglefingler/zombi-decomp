#pragma once

#include <string>
#include <vector>

// The developer console's command lines, Source's way (docs/devconsole.md, Syntax): commands are
// separated by `;` and line ends outside quotes, `//` starts a comment to the line's end, and a
// command's words by spaces, a "quoted" word keeping its spaces and semicolons.
namespace devconsole {

using Words = std::vector<std::string>;

// The commands of a line or a file, each as its words (the first is the name); empty ones dropped.
std::vector<Words> parseCommands(const std::string& text);

// The words back as a command line, quoting those that need it (so parseCommands gives them back).
std::string joinWords(const Words& words);

// For Tab: the line's last command, split into its words so far; `open` when the last word is
// being typed (no space after it yet).
Words lastCommandWords(const std::string& line, bool& open);

}  // namespace devconsole
