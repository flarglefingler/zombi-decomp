#pragma once

#include <string>
#include <vector>

#include "core/types.h"

// The retail game's own developer features, which ZOMBI turns on by environment variable and
// otherwise leaves exactly as retail has them (off): docs/debug_features.md lists every feature, its
// addresses and what could not be traced. Both binaries read it (the window and the gamecode
// library), each variable once at the first ask.
//
//   ZD_DEBUG=all                     everything below
//   ZD_DEBUG=menu,launcher,...       a list of features; a leading '-' takes one out ("all,-cheats")
//   ZD_DEBUG_MENU=1                  the DLL's developer menus (pause / Debug / Cheat pages)
//   ZD_MAP_LAUNCHER=1                the top menu's MAP LAUNCHER row (the level list)
//   ZD_CHEATS=<list>                 the Universe's m_CheatMode_* flags, on from the start
//   ZD_DEBUG_DISPLAYS=<list>         the Universe's m_DebugMode_* / m_DebugOptions_* flags, on from the start
//   ZD_REGION=EU|US|JP|GER           the exe's /Region: switch (JP turns the Japanese version on)
//   ZD_EXE_FLAGS="/maxdtframes:30"   the exe's own command-line switches that reach this port
namespace core {

enum class DebugFeature : u8 { Menu, Launcher, Cheats, Displays };

// Whether the feature is on: through ZD_DEBUG's list or its own variable
bool debugFeature(DebugFeature feature);

// The words of ZD_CHEATS (or, with the feature on through ZD_DEBUG alone, every cheat) and of
// ZD_DEBUG_DISPLAYS, lower case. A word is the flag's short name (docs/debug_features.md, 2 and 3).
const std::vector<std::string>& debugCheatWords();
const std::vector<std::string>& debugDisplayWords();
bool debugWordHas(const std::vector<std::string>& words, const char* word);
// A "name=value" word's value (-1 when none)
i32 debugWordValue(const std::vector<std::string>& words, const char* name);

// ZD_REGION as the exe's /Region: stores it: 0x70 EU, 1 US, 2 JP, 0x40 GER, -1 none (DAT_00D326E4)
i32 debugRegion();

// ZD_EXE_FLAGS's switches (a space-separated list in the exe's own spelling, "/name" or "/name:n"):
// the number after the colon of a switch ("maxdtframes"), -2 when the switch is absent, -1 when it has no number
i32 debugExeFlag(const char* name);

// The one line the window prints at the start: which features are on and how to use them
std::string debugStartupLine();

}  // namespace core
