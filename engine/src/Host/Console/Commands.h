#pragma once

#include <functional>
#include <string>
#include <vector>

#include "Console/CommandLine.h"
#include "Gear/Types.h"

namespace LyN::BigFile {
class Library;
}
namespace Host::Tools {
class PlayerSession;
}

// Commands (header): the developer console's commands (ZD_CONSOLE, docs/after-finishing/dev-console.md). Every command
// routes to something that already exists: the DLL's own Cheat and Debug pages by name (GameCommands.cpp, through the
// tools' interface of the gamecode, Abi/Inspection.h), the player's options of ZOMBI --headless and ZOMBI --play
// (PlayerCommands.cpp), and the console's own help and screen (ConsoleCommands.cpp). Ours; the retail game has none.
namespace Host::Console {

// How a printed line is drawn: what was typed, what a command answered, what it refused
enum class Tone : u8 { Input, Output, Error };

// What the commands reach: the play session while the player is in play (null in the menus and the logos), and the
// level library
struct Services {
    std::function<Host::Tools::PlayerSession*()> session;
    const LyN::BigFile::Library* library = nullptr;
};

// What a command is given
struct Context {
    Services& services;
    std::function<void(const std::string& text, Tone tone)> print;
    std::function<void()> clear;  // the screen's lines

    void say(const std::string& text) const { print(text, Tone::Output); }
    void fail(const std::string& text) const { print(text, Tone::Error); }
};

struct Command {
    std::string name;
    std::string usage;  // "teleport <x> <y> <z> [yaw]"
    std::string help;   // one line
    std::function<void(Context&, const Words&)> run;
};

// The commands, in the order help lists them
const std::vector<Command>& commands();

// Runs one command (its words, the first the name): a command of the table, or the word of a Cheat page row used as a
// command (`god`, `buddha`, ... = `cheat god`). Prints the answer through the context.
void runCommand(Context& context, const Words& words);

// The names a Tab can complete the word at `index` of a line's words to, among those that start with `prefix`
std::vector<std::string> completions(Services& services, const Words& before, const std::string& prefix);

// The groups of the table, each appended by its file
void addBuiltinCommands(std::vector<Command>& table);  // ConsoleCommands.cpp: help, clear, switches, aspect
void addGameCommands(std::vector<Command>& table);     // GameCommands.cpp: cheat, debug, display, notarget
void addPlayerCommands(std::vector<Command>& table);   // PlayerCommands.cpp: pos, teleport, give, weapon, area ...

// The play session while the player is in play and spawned, else null with a refusal printed
Host::Tools::PlayerSession* playingSession(Context& context);

}  // namespace Host::Console
