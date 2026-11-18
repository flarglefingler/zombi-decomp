#include "App/DataFolder.h"

#include <filesystem>
#include <fstream>

#include "Platform/Platform.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::App {

namespace {

// The repository's reference copy, from the working directory (run from the repository's root)
constexpr const char* kDeveloperData = "references/app_339230/depot_339231/Data";

// The file in the config folder that remembers the picker's choice
constexpr const char* kRememberedFile = "data_folder.txt";

// The user's config folder:
// ZD_CONFIG_DIR, else the OS's folder for the game's files (Platform::userDataDir; on macOS
// ~/Library/Application Support/zdecomp). Empty when there's no HOME.
std::filesystem::path configDir() {
    if (const char* override = Gear::switchGet("ZD_CONFIG_DIR")) return override;

    return Host::Platform::userDataDir();
}

// A folder with at least one .bfz archive (big::Library reads every .bfz in it)
bool holdsArchives(const std::filesystem::path& folder) {
    std::error_code error;
    if (!std::filesystem::is_directory(folder, error)) return false;

    for (const auto& entry : std::filesystem::directory_iterator(folder, error)) {
        if (entry.path().extension() == ".bfz") return true;
    }

    return false;
}

std::filesystem::path rememberedFolder() {
    const std::filesystem::path dir = configDir();
    if (dir.empty()) return {};

    std::ifstream in(dir / kRememberedFile);
    std::string line;
    std::getline(in, line);
    return line;
}

void rememberFolder(const std::filesystem::path& folder) {
    const std::filesystem::path dir = configDir();
    if (dir.empty()) return;

    std::error_code error;
    std::filesystem::create_directories(dir, error);

    std::ofstream out(dir / kRememberedFile);
    out << folder.string() << "\n";
    if (!out) LOG_ERROR("can't remember the Data folder in %s", (dir / kRememberedFile).c_str());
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

    const std::filesystem::path candidates[] = {
        Host::Platform::resourcesDir() / "Data",
        Host::Platform::bundleParentDir() / "Data",
        rememberedFolder(),
        kDeveloperData,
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

    LOG_ERROR("no game Data folder: pass --data <folder> (the game's Data folder, with the .bfz archives), "
              "clone it into ZOMBI.app with `ninja zombi_data`, or put it next to ZOMBI.app as Data");
    return "";
}

}  // namespace Host::App
