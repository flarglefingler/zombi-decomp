#pragma once

#include <string>

// The game's Data folder for ZOMBI.app (docs/engine.md, The game data). ZOMBI.exe reads its
// Data folder from beside itself; the app looks for the user's copy in these places, in order:
//   1. --data (given on the command line), taken as it is;
//   2. ZOMBI.app/Contents/Resources/Data (what `ninja zombi_data` clones there);
//   3. a Data folder next to ZOMBI.app;
//   4. the folder the picker chose on an earlier launch, remembered in the config folder;
//   5. references/app_339230/depot_339231/Data from the working directory, a developer's fallback
//      (the repository's reference copy, run from the repository's root);
//   6. with DataPrompt::picker only (the plain boot), a native folder picker, whose choice is
//      remembered for step 4.
// A folder counts when it holds at least one .bfz archive.
namespace Host::App {

enum class DataPrompt {
    never,   // headless, offscreen and direct starts: an error when nothing is found
    picker,  // the plain boot: ask the user
};

// The Data folder, or empty when there's none (the reason logged) or the picker was cancelled.
std::string findDataFolder(const std::string& given, DataPrompt prompt);

#ifndef __APPLE__
// What the start-up box says on Windows and Linux when findDataFolder found nothing (and, for the plain boot, the picker was
// cancelled): the folders it looked in and the three ways to give it the Data folder, so a first run without the game's
// files ends in a message that names them and not a silent exit. The macOS box keeps the exe's own text alone
// (docs/deviations.md, Fatal errors; docs/after-finishing/windows-linux-port.md).
std::string dataSearchReport();
#endif

// The files the exe reads from its install folder, the Data folder's parent: AIFunctionsMapping.txt (0x61E5F0), checked
// against the compiled function table (LyN/AiNative/Engine.h, Engine::verifyFunctionsMapping). Silent when the file is
// not there, as a copy of the Data folder alone has none. Call it once, after findDataFolder.
void verifyInstallFiles(const std::string& dataFolder);

}  // namespace Host::App
