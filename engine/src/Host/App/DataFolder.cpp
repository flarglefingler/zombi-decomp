// DataFolder: where ZOMBI.app finds the game's Data folder, and the picker that asks for it.
//
// findDataFolder walks the places listed in DataFolder.h in order (the command line, the app's own
// Resources, beside the app, the folder remembered from an earlier launch, the repository's reference
// copy) and, for the plain boot only, ends in a native folder picker whose choice is remembered in the
// config folder (data_folder.txt). A folder counts when it holds at least one .bfz archive.
// Host code of ours: ZOMBI.exe reads its Data folder from beside itself and has nothing like this
// (docs/engine.md, The game data).

#include "App/DataFolder.h"

#include <filesystem>
#include <fstream>

#include "AiNative/Engine.h"
#include "Platform/Platform.h"
#include "Gear/Core/Portable.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::App {

namespace {

// The repository's reference copy, from the working directory (run from the repository's root)
constexpr const char* kDeveloperData = "references/app_339230/depot_339231/Data";

// The file in the config folder that remembers the picker's choice
constexpr const char* kRememberedFile = "data_folder.txt";

// The extension of the game's archives (big::Library reads every file with it)
constexpr const char* kArchiveExtension = ".bfz";

// The file the exe reads from its install folder, beside Data (0x61E5F0)
constexpr const char* kFunctionsMappingFile = "AIFunctionsMapping.txt";

// The user's config folder:
// ZD_CONFIG_DIR, else the OS's folder for the game's files (Platform::userDataDir; on macOS
// ~/Library/Application Support/zdecomp). Empty when there's no HOME.
std::filesystem::path configDir() {
    if (const char* overrideFolder = Gear::switchGet("ZD_CONFIG_DIR")) return overrideFolder;

    return Host::Platform::userDataDir();
}

// A folder with at least one .bfz archive (big::Library reads every .bfz in it)
bool holdsArchives(const std::filesystem::path& folder) {
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) return false;

    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        if (entry.path().extension() == kArchiveExtension) return true;
    }

    return false;
}

// The folder the picker chose on an earlier launch (empty when there is none)
std::filesystem::path rememberedFolder() {
    const std::filesystem::path configFolder = configDir();
    if (configFolder.empty()) return {};

    std::ifstream remembered(configFolder / kRememberedFile);
    std::string line;
    std::getline(remembered, line);
    return line;
}

// Writes the picker's choice for the next launch
void rememberFolder(const std::filesystem::path& folder) {
    const std::filesystem::path configFolder = configDir();
    if (configFolder.empty()) return;

    std::error_code error;
    std::filesystem::create_directories(configFolder, error);

    std::ofstream remembered(configFolder / kRememberedFile);
    remembered << folder.string() << "\n";
    if (!remembered)
        LOG_ERROR("can't remember the Data folder in %s", Gear::printable(configFolder / kRememberedFile).c_str());
}

// The plain boot's picker, asked again until the folder holds archives or it's cancelled
std::filesystem::path pickFolder() {
    const char* message = "Choose the game's Data folder (the one with the .bfz archives).";
    while (true) {
        const std::string chosen = Host::Platform::chooseFolder(message);
        if (chosen.empty()) return {};

        if (holdsArchives(chosen)) return chosen;

        message = "That folder has no .bfz archives. Choose the game's Data folder.";
    }
}

}  // namespace

std::string findDataFolder(const std::string& given, DataPrompt prompt) {
    if (!given.empty()) return given;

    // Steps 2 to 5 of DataFolder.h, in order
    const std::filesystem::path candidates[] = {
        Host::Platform::resourcesDir() / "Data",    // inside ZOMBI.app
        Host::Platform::bundleParentDir() / "Data",  // next to ZOMBI.app
        rememberedFolder(),                          // the picker's earlier choice
        kDeveloperData,                              // the repository's reference copy
    };
    for (const std::filesystem::path& candidate : candidates) {
        if (!candidate.empty() && holdsArchives(candidate)) return candidate.string();
    }

    if (prompt == DataPrompt::picker) {
        const std::filesystem::path chosen = pickFolder();
        if (chosen.empty()) {
            LOG_ERROR("no Data folder chosen");
            return "";
        }

        rememberFolder(chosen);
        return chosen.string();
    }

#ifdef __APPLE__
    LOG_ERROR("no game Data folder: pass --data <folder> (the game's Data folder, with the .bfz archives), "
              "clone it into ZOMBI.app with `ninja zombi_data`, or put it next to ZOMBI.app as Data");
#else
    LOG_ERROR("no game Data folder: pass --data <folder> (the game's Data folder, with the .bfz archives), "
              "link it into the package with `ninja zombi_data`, or put it next to the program as Data");
#endif
    return "";
}

#ifndef __APPLE__
std::string dataSearchReport() {
    const std::filesystem::path remembered = rememberedFolder();
    std::string text = "The game's Data folder (the one that holds the .bfz archives) was not found.\nLooked in:\n  ";
    text += (Host::Platform::bundleParentDir() / "Data").string() + "\n  ";
    text += (Host::Platform::resourcesDir() / "Data").string() + "\n";
    if (!remembered.empty()) text += "  " + remembered.string() + " (chosen earlier)\n";

    text +=
        "Put a folder named Data next to the program, start it with --data \"<folder>\", or start it again and choose the "
        "folder in the window that asks. The log file has the details.";
    return text;
}
#endif

void verifyInstallFiles(const std::string& dataFolder) {
    // The install folder is the Data folder's parent (a trailing slash on the given path is not a folder name)
    std::filesystem::path data(dataFolder);
    if (!data.has_filename()) data = data.parent_path();

    LyN::AiNative::Engine::verifyFunctionsMapping((data.parent_path() / kFunctionsMappingFile).string());
}

}  // namespace Host::App
