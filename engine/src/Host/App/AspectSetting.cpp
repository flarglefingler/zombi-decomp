// AspectSetting: reads and keeps the setting "Aspect: Letterbox (classic) / Fill" (AspectSetting.h). Ours.

#include "App/AspectSetting.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "Gear/Core/Portable.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Platform/Platform.h"

namespace Host::App {

namespace {

// The file in the config folder that keeps the choice: one word, letterbox or fill
constexpr const char* kSettingFile = "aspect.cfg";

std::filesystem::path settingPath() {
    std::filesystem::path folder;
    if (const char* overrideFolder = Gear::switchGet("ZD_CONFIG_DIR"))
        folder = overrideFolder;
    else
        folder = Host::Platform::userDataDir();

    if (folder.empty()) return {};

    return folder / kSettingFile;
}

}  // namespace

void aspectSettingLoad(bool readFile) {
    Host::Render::AspectMode mode = Host::Render::kDefaultAspectMode;

    if (const char* asked = Gear::switchGet("ZD_ASPECT")) {
        if (!Host::Render::aspectModeParse(asked, mode)) LOG_ERROR("ZD_ASPECT=%s: letterbox or fill", asked);
    } else if (readFile) {
        const std::filesystem::path path = settingPath();
        std::string word;
        if (!path.empty() && std::ifstream(path) >> word) {
            if (!Host::Render::aspectModeParse(word.c_str(), mode))
                LOG_ERROR("%s: '%s' is not letterbox or fill", Gear::printable(path).c_str(), word.c_str());
        }
    }

    Host::Render::aspectModeSet(mode);
}

bool aspectSettingApply(Host::Render::AspectMode mode) {
    Host::Render::aspectModeSet(mode);

    // A run whose mode ZD_ASPECT fixed keeps nothing
    if (Gear::switchGet("ZD_ASPECT")) return true;

    const std::filesystem::path path = settingPath();
    if (path.empty()) return false;

    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);

    std::ofstream file(path);
    file << Host::Render::aspectModeName(mode) << "\n";

    return bool(file);
}

}  // namespace Host::App
