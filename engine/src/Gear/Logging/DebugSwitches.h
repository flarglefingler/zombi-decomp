#pragma once

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "Gear/Types.h"

// DebugSwitches: the declared ZD_* environment variables of the engine and the retail developer features they turn
// on. This header holds the row type of the switch table (DebugSwitch) with its lookup and its printout, switchGet
// (the one way the code reads a switch), the developer-feature switches (ZD_DEBUG and its words: menu, launcher,
// cheats, displays) and the two parsed values the exe's command line has (ZD_REGION, ZD_EXE_FLAGS). The table
// itself is DebugSwitchTable.cpp; the parsing is DebugSwitches.cpp. Specified by docs/debug_switches.md (generated
// from the table) and docs/debug_features.md.
// Was: debug_switches.h (and its source debug_switches.cpp).
//
// Every ZD_* environment variable the engine reads is declared once, in DebugSwitchTable.cpp (its name, how the value
// is read, what it does): `ZOMBI --list-switches` prints that table and docs/debug_switches.md is generated from it
// (tools/debug_switches.py). The names are frozen: scripts, docs and the regress cases spell them. The code reads one
// with switchGet, which is getenv under a name that says "this is a declared switch" (tools/debug_switches.py check
// compares every name read in engine/src with the table).
//
// The retail game's own developer features, which ZOMBI turns on by environment variable and
// otherwise leaves exactly as retail has them (off): docs/debug_features.md lists every feature, its
// addresses and what could not be traced. Both binaries read it (the window and the gamecode
// library), each variable once at the first ask.
//
//   ZD_DEBUG=all                     every tool below, available: the menus, the map launcher, the Cheat and Display
//                                    pages. Every cheat flag and every display flag starts OFF (retail's state): the
//                                    pages toggle them, ZD_CHEATS / ZD_DEBUG_DISPLAYS (or cheatson / displayson) turn
//                                    some on from the start
//   ZD_DEBUG=menu,launcher,...       a list of features; a leading '-' takes one out ("all,-cheats"); `cheatson` is
//                                    every cheat flag on from the start, `displayson` every display flag (the DLL's)
//   ZD_DEBUG_MENU=1                  the DLL's developer menus (pause / Debug / Cheat pages)
//   ZD_MAP_LAUNCHER=1                the top menu's MAP LAUNCHER row (the level list)
//   ZD_CHEATS=<list>                 the Universe's m_CheatMode_* flags, on from the start (`all` or `1`: every one)
//   ZD_DEBUG_DISPLAYS=<list>         the Universe's m_DebugMode_* / m_DebugOptions_* flags, on from the start (`all`:
//                                    every one of the DLL's; the mission tree is only ever asked by name)
//   ZD_REGION=EU|US|JP|GER           the exe's /Region: switch (JP turns the Japanese version on)
//   ZD_EXE_FLAGS="/maxdtframes:30"   the exe's own command-line switches that reach this port
namespace Gear {

// A declared switch: `kind` says how the value is read (set: present turns it on, on: present, not empty and not "0",
// number, text, list, path), `area` groups the table
struct DebugSwitch {
    const char* name;
    const char* kind;
    const char* area;
    const char* description;
};

// The table, in the order of DebugSwitchTable.cpp
const std::vector<DebugSwitch>& debugSwitches();

// The row of a name, or null when no switch has it
const DebugSwitch* debugSwitchFind(const char* name);

// The value of a declared switch, null when it is not set: exactly getenv, so the default and the parsing stay each
// call site's own
inline const char* switchGet(const char* name) { return std::getenv(name); }

// `ZOMBI --list-switches`: one line a switch, grouped by area
void debugSwitchesPrint(std::FILE* out);

enum class DebugFeature : u8 { Menu, Launcher, Cheats, Displays };

// Whether the feature is on: through ZD_DEBUG's list or its own variable
bool debugFeature(DebugFeature feature);

// The words of ZD_CHEATS and of ZD_DEBUG_DISPLAYS (plus `all` for ZD_DEBUG's cheatson / displayson), lower case; empty
// with ZD_DEBUG=all alone: the tools are there, no flag is on. A word is the flag's short name
// (docs/debug_features.md, 2 and 3).
const std::vector<std::string>& debugCheatWords();
const std::vector<std::string>& debugDisplayWords();

// The word is there, or `all` is (every flag of the DLL's)
bool debugWordHas(const std::vector<std::string>& words, const char* word);

// The word is there by name: `all` doesn't count (the mission tree's)
bool debugWordNamed(const std::vector<std::string>& words, const char* word);

// A "name=value" word's value (-1 when none)
i32 debugWordValue(const std::vector<std::string>& words, const char* name);

// ZD_REGION as the exe's /Region: stores it: 0x70 EU, 1 US, 2 JP, 0x40 GER, -1 none (DAT_00D326E4)
i32 debugRegion();

// ZD_EXE_FLAGS's switches (a space-separated list in the exe's own spelling, "/name" or "/name:n"):
// the number after the colon of a switch ("maxdtframes"), -2 when the switch is absent, -1 when it has no number
i32 debugExeFlag(const char* name);

// The one line the window prints at the start: which features are on and how to use them
std::string debugStartupLine();

}  // namespace Gear
