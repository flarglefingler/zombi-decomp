#include "Gear/Logging/Log.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <unistd.h>
#include <vector>

#include "Gear/Logging/DebugSwitches.h"

// The writers of Log.h: format (printf into a std::string), log and logCoded (a line on stderr, plain or coded), the
// handler for an exception nobody catches (installFatalHandler) and the guard that points the offline entry points
// away from the real saves and config (isolateUserFolders).
// Was: log.cpp, fatal.cpp.

namespace Gear {

std::string format(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);

    va_list copy;
    va_copy(copy, args);
    int length = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);

    std::vector<char> buffer(length > 0 ? length + 1 : 1);
    std::vsnprintf(buffer.data(), buffer.size(), fmt, args);
    va_end(args);

    return std::string(buffer.data());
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

// What the handler of installFatalHandler exits with
constexpr int kFatalExitStatus = 3;

// The folder isolateUserFolders made, removed at exit
std::string offlineFolder;

void removeOfflineFolder() {
    std::error_code error;
    if (!offlineFolder.empty()) std::filesystem::remove_all(offlineFolder, error);
}

}  // namespace

void isolateUserFolders() {
    const bool save = Gear::switchGet("ZD_SAVE_DIR") != nullptr;
    const bool config = Gear::switchGet("ZD_CONFIG_DIR") != nullptr;
    if (save && config) return;

    std::error_code error;
    std::string pattern = (std::filesystem::temp_directory_path(error) / "zd-offline-XXXXXX").string();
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
            if (std::exception_ptr thrown = std::current_exception()) std::rethrow_exception(thrown);
            std::fprintf(stderr, "fatal: terminate called\n");
        } catch (const std::exception& ex) {
            std::fprintf(stderr, "fatal: %s\n", ex.what());
        } catch (...) {
            std::fprintf(stderr, "fatal: unknown exception\n");
        }

        std::fflush(stderr);
        _exit(kFatalExitStatus);
    });
}

}  // namespace Gear
