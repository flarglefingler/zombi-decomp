#include "Gear/Logging/Log.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <unistd.h>

#include "Gear/Logging/DebugSwitches.h"

// Log (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Log.cpp                            (no class of its own)
//   Fatal.cpp                          (no class of its own)

namespace Gear {

std::string format(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    va_list copy;
    va_copy(copy, args);
    int n = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    std::vector<char> buf(n > 0 ? n + 1 : 1);
    std::vsnprintf(buf.data(), buf.size(), fmt, args);
    va_end(args);

    return std::string(buf.data());
}

std::string codedLine(const char* tag, Severity severity, int code, const char* text) {
    static const char* const names[] = {"MSG", "WAR", "ERR", "FAT"};
    return format("[%s]%s%04d: %s", tag, names[static_cast<int>(severity)], code, text);
}

void logCoded(const char* tag, Severity severity, int code, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    va_list copy;
    va_copy(copy, args);
    const int length = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    std::vector<char> text(length > 0 ? size_t(length) + 1 : 1);
    std::vsnprintf(text.data(), text.size(), fmt, args);
    va_end(args);

    std::fprintf(stderr, "%s\n", codedLine(tag, severity, code, text.data()).c_str());
}

void log(LogLevel level, const char* fmt, ...) {
    static const char* const prefixes[] = {"", "warning: ", "error: "};
    std::fputs(prefixes[static_cast<int>(level)], stderr);
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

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
