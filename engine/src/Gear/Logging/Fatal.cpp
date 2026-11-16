#include "Gear/Logging/Fatal.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <unistd.h>
#include "Gear/Logging/DebugSwitches.h"

namespace Gear {

namespace {
std::string offlineFolder;
void removeOfflineFolder() {
    std::error_code ec;
    if (!offlineFolder.empty()) std::filesystem::remove_all(offlineFolder, ec);
}
}  // namespace

void isolateUserFolders() {
    const bool save = Gear::switchGet("ZD_SAVE_DIR") != nullptr, config = Gear::switchGet("ZD_CONFIG_DIR") != nullptr;
    if (save && config) return;
    std::error_code ec;
    std::string pattern = (std::filesystem::temp_directory_path(ec) / "zd-offline-XXXXXX").string();
    if (!mkdtemp(pattern.data())) return;
    offlineFolder = pattern;
    if (!save) setenv("ZD_SAVE_DIR", (pattern + "/saves").c_str(), 1);
    if (!config) setenv("ZD_CONFIG_DIR", (pattern + "/config").c_str(), 1);
    std::atexit(removeOfflineFolder);
    std::fprintf(stderr, "offline: %s%s unset, using %s (the real saves and config are untouched)\n",
                 save ? "" : "ZD_SAVE_DIR ", config ? "" : "ZD_CONFIG_DIR", pattern.c_str());
}

void installFatalHandler() {
    isolateUserFolders();
    std::set_terminate([] {
        try {
            if (std::exception_ptr e = std::current_exception()) std::rethrow_exception(e);
            std::fprintf(stderr, "fatal: terminate called\n");
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "fatal: %s\n", ex.what());
        } catch (...) {
            std::fprintf(stderr, "fatal: unknown exception\n");
        }

        std::fflush(stderr);
        _exit(3);
    });
}

}  // namespace Gear
