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
// The exe's own launch options (`/Region:JP`, `/maxdtframes:30`, `/RagdollMaxCount:2`...: Host/App/ExeOptions.h) may stand
// among the arguments of every mode; they are taken out of the command line before the rest reads it.
//
// Without a Data folder on the command line, both look for one (App/DataFolder.h); only the
// plain boot ever opens a picker.

#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "App/AspectSetting.h"
#include "App/DataFolder.h"
#include "App/ExeOptions.h"
#include "App/Viewer.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/CrashLog.h"
#include "Gear/Logging/FatalBox.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/LogSink.h"
#include "Platform/Platform.h"
#include "Tools/Play/PlayerTool.h"

#ifdef _WIN32
#include "Platform/Windows/Console.h"
#endif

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
    Host::App::verifyInstallFiles(dataFolder);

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
#ifdef _WIN32
    // ZOMBI.exe is a GUI-subsystem program (no console window beside the game): the terminal it was started from, if any, is
    // joined first, so that the modes below print where the tester ran them (Platform/Windows/Console.cpp)
    Host::Platform::attachParentConsole();
#endif

    // The exe's own options (0x5FEA10) come out of the arguments first: the modes below see only their own
    std::vector<char*> arguments;
    Host::App::exeOptionsFromCommandLine(argc, argv, arguments);
    argc = int(arguments.size());
    arguments.push_back(nullptr);
    argv = arguments.data();

    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "--list-switches")) {
            Gear::debugSwitchesPrint(stdout);
            return 0;
        }
    }

    const bool headless = argc > 1 && std::strcmp(argv[1], "--headless") == 0;
    if (headless) return runHeadless(argc, argv);

    // A screenshot or front-end-play run is offline too: it must not write the player's real saves
    bool installedFatalHandler = false;
    bool windowed = true;  // the run ends in the window (no offline option below)
    for (int i = 1; i < argc; i++) {
        const bool offlineRun = !std::strcmp(argv[i], "--screenshot") || !std::strcmp(argv[i], "--front-end-play");
        if (offlineRun) {
            if (!installedFatalHandler) Gear::installFatalHandler();
            installedFatalHandler = true;
        }

        // A replay, the world-group listing and the boot's frame at a time also end without a window
        const bool offlineOutput = offlineRun || !std::strcmp(argv[i], "--replay") ||
                                   !std::strcmp(argv[i], "--list-wogs") || !std::strcmp(argv[i], "--boot-time");
        if (offlineOutput) windowed = false;
    }

    // The windowed game shows a box where the exe crashes or boxes (Gear/Logging/FatalBox.h, docs/deviations.md 20): an
    // uncaught exception, a failed assert, a start-up failure. The offline runs never do.
    if (windowed) {
        Gear::setFatalBox(&Host::Platform::fatalBox);
        Gear::installWindowedFatalHandler();

        // The windowed game keeps a log file (Gear/Logging/LogFile.h), and its stderr leaves out the status lines
        Gear::useWindowedLog(Host::Platform::logDir());
        // and a crash's signal and stack go into it (ours: coop.md 12.29, a friend's report)
        Gear::installCrashLog();

        // The exe's options this port accepts and does not act on (docs/formats/engine_options.md): said once, and only when
        // one was given
        std::string ignored;
        for (const std::string& name : Host::App::ignoredOptions(Host::App::exeOptions())) {
            ignored += (ignored.empty() ? "" : ", ") + name;
        }

        if (!ignored.empty()) LOG_INFO("exe options accepted and not acted on in this port: %s", ignored.c_str());
    }

    // The setting "Aspect: Letterbox (classic) / Fill" (docs/after-finishing/widescreen.md): ZD_ASPECT, or for the window
    // the config folder's aspect.cfg
    Host::App::aspectSettingLoad(windowed);

    // The window's title is the game's name alone; the version is in Info.plist and the console's overlay
    return viewerMain(argc, argv, "ZOMBI");
}
