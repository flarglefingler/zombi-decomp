#pragma once

#include <string>
#include <vector>

#include "Gear/Types.h"

// DeveloperRows (header): the rows of the DLL's Cheat page and Debug pages by name, for the host's developer console
// (ZD_CONSOLE, docs/after-finishing/dev-console.md). The console is ours; the rows are the game's. A row is pressed
// by the page's own confirm (CheatMenu::change, 0x101250B0, and DebugMenu::pick, 0x10122740), so a flag is set by the
// code that sets it when the page is used and the rest of the gamecode reads it as it reads it in retail.
namespace Rabbids {

// One row as the console lists it: its group (the console's commands: `cheat` is the Cheat page, `display` the Debug
// pages' Display page, `debug` their General, Tracking and Ai Director pages), the word the console calls it by (the
// words of ZD_CHEATS and ZD_DEBUG_DISPLAYS where the row has one), the DLL's label and the value its page shows
struct DeveloperRow {
    std::string group;  // "cheat", "debug" or "display"
    std::string word;
    std::string label;
    std::string value;
};

// Every row of the pages that has a value or an action, in the pages' order; empty without the game's universe
std::vector<DeveloperRow> developerRows();

// Presses a row. `value` null: once, as a confirm does. "on" / "off": until its value reads that (a row that shows On
// or Off). A number (-1 to 4 for xp, -1 to 5 for drc), or "off" for -1: until the level reads it. The name of a
// difficulty (easy, medium, hard) for initlevel. Returns whether it was done; `answer` is the row's label and value
// after, or why not.
bool developerRowPress(const std::string& group, const std::string& word, const char* value, std::string& answer);

}  // namespace Rabbids
