// ZOMBI.app's executable (docs/engine.md, The ZOMBI app): one program, two modes.
//
//   ZOMBI [options] [+console commands]
//       the window (viewer.cpp): launched plainly, the game's boot (the logos, the start screen,
//       the menu), with the developer console inside
//   ZOMBI --headless [<Data dir> | --data <Data dir>] [options]
//       the player without a window (Tools/Play/player.cpp), its numbers printed, for the regression
//       checks
//   ZOMBI --list-switches
//       the table of the ZD_* environment variables (Gear/Logging/DebugSwitchTable.cpp), then exit
//
// Without a Data folder on the command line, both look for one (App/DataFolder.h); only the
// plain boot ever opens a picker.

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "App/DataFolder.h"
#include "App/Viewer.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Fatal.h"
#include "Tools/Play/PlayerTool.h"

namespace {

// --headless: the Data folder given first (as the former zd_player took it) or with --data, else
// looked for (never with a picker); then the headless mode, with argv[1] the folder.
int runHeadless(int argc, char** argv) {
    Gear::installFatalHandler();  // a bad argument prints and exits instead of opening the crash window
    std::vector<std::string> options(argv + 2, argv + argc);  // after "ZOMBI --headless"

    // No options: the headless mode's usage
    if (options.empty()) return headlessMain(1, argv);

    std::string given;  // the Data folder from the command line, if any
    std::error_code error;
    if (std::filesystem::is_directory(options[0], error)) {
        given = options[0];
        options.erase(options.begin());
    } else if (options[0] == "--data" && options.size() >= 2) {
        given = options[1];
        options.erase(options.begin(), options.begin() + 2);
    }

    const std::string dataFolder = Host::App::findDataFolder(given, Host::App::DataPrompt::never);
    if (dataFolder.empty()) return 2;

    std::vector<std::string> arguments{argv[0], dataFolder};
    arguments.insert(arguments.end(), options.begin(), options.end());

    std::vector<char*> pointers;
    for (std::string& argument : arguments) {
        pointers.push_back(argument.data());
    }

    pointers.push_back(nullptr);

    const int count = int(arguments.size());
    return headlessMain(count, pointers.data());
}

}  // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "--list-switches")) {
            Gear::debugSwitchesPrint(stdout);
            return 0;
        }
    }

    const bool headless = argc > 1 && std::strcmp(argv[1], "--headless") == 0;
    if (headless) return runHeadless(argc, argv);

    // A screenshot or front-end-play run is offline too: it must not write the player's real saves
    for (int i = 1; i < argc; i++) {
        const bool offlineRun = !std::strcmp(argv[i], "--screenshot") || !std::strcmp(argv[i], "--front-end-play");
        if (offlineRun) {
            Gear::installFatalHandler();
            break;
        }
    }

    // The window's title is the game's name alone; the version is in Info.plist and the console's overlay
    return viewerMain(argc, argv, "ZOMBI");
}
