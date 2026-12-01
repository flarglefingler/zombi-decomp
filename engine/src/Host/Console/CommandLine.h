#pragma once

#include <string>
#include <vector>

// CommandLine (header): how the developer console reads a typed line (ZD_CONSOLE,
// docs/after-finishing/dev-console.md). Commands are separated by `;` outside quotes; a command's words by spaces; a
// "quoted" word keeps its spaces and semicolons. Ours.
namespace Host::Console {

using Words = std::vector<std::string>;

// The commands of a line, each as its words (the first is the command's name); empty commands are dropped
std::vector<Words> parseCommands(const std::string& line);

}  // namespace Host::Console
