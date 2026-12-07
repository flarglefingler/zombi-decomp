// Portable (source): what Portable.h declares without an inline body: the user's folders (Windows and Linux) and, on Windows,
// the three functions that have no inline POSIX twin. Built into Windows and Linux builds only (CMakeLists.txt; macOS
// spells its folders in Host/Platform/MacOS/Folders.cpp). Unverified: compiled for Windows with mingw-w64 and for Linux with
// clang against a Debian sysroot, never run (docs/after-finishing/windows-linux-port.md).
#include "Gear/Core/Portable.h"

#ifndef __APPLE__

#ifdef _WIN32
#include <windows.h>
// (initguid.h before knownfolders.h defines the KNOWNFOLDERIDs in this file instead of asking for a GUID library)
#include <initguid.h>
#include <knownfolders.h>
#include <shlobj.h>

#include <cstdio>
#include <random>
#endif

namespace Gear {

namespace {

#ifdef _WIN32

// A Known Folder as a path; empty when the system does not have it. The wide string it gives is freed with CoTaskMemFree.
std::filesystem::path knownFolder(const KNOWNFOLDERID& id) {
    PWSTR wide = nullptr;
    if (FAILED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &wide)) || !wide) {
        CoTaskMemFree(wide);
        return {};
    }

    std::filesystem::path folder(wide);
    CoTaskMemFree(wide);
    return folder;
}

// The thread that ran the program's static initialisation: an executable's main thread (a library's would be the thread
// that loaded it, which the host does for the gamecode from the main thread too)
const DWORD kStartThread = GetCurrentThreadId();

#else

// $name when it is set and an absolute path (the XDG rule: a relative one is ignored), else `fallback` under $HOME
std::filesystem::path xdgFolder(const char* name, const char* fallback) {
    if (const char* value = std::getenv(name)) {
        const std::filesystem::path folder(value);
        if (folder.is_absolute()) return folder;
    }

    const char* home = std::getenv("HOME");
    if (!home || !*home) return {};

    return std::filesystem::path(home) / fallback;
}

#endif

}  // namespace

#ifdef _WIN32

std::filesystem::path userDataFolder() {
    const std::filesystem::path roaming = knownFolder(FOLDERID_RoamingAppData);
    return roaming.empty() ? std::filesystem::path() : roaming / "zdecomp";
}

std::filesystem::path logFolder() {
    // (in %APPDATA% beside the saves, so a person who is asked for the log finds it where the README says)
    const std::filesystem::path roaming = knownFolder(FOLDERID_RoamingAppData);
    return roaming.empty() ? std::filesystem::path() : roaming / "zdecomp" / "logs";
}

bool isMainThread() { return GetCurrentThreadId() == kStartThread; }

std::string makeTempFolder(const std::string& prefix) {
    std::error_code error;
    const std::filesystem::path temp = std::filesystem::temp_directory_path(error);
    if (error) return {};

    // An unpredictable suffix from the system's random device; tried a few times in case the name is taken
    std::random_device random;
    for (int attempt = 0; attempt < 16; attempt++) {
        char suffix[16];
        std::snprintf(suffix, sizeof(suffix), "%08x", unsigned(random()));
        const std::filesystem::path folder = temp / (prefix + suffix);
        if (std::filesystem::create_directory(folder, error) && !error) return folder.string();
    }

    return {};
}

std::vector<std::string> backtraceLines(int limit) {
    void* frames[64];
    const int wanted = limit < 64 ? limit : 64;
    const USHORT count = CaptureStackBackTrace(0, DWORD(wanted), frames, nullptr);

    std::vector<std::string> lines;
    for (USHORT i = 0; i < count; i++) {
        char text[32];
        std::snprintf(text, sizeof(text), "%p", frames[i]);
        lines.push_back(text);
    }

    return lines;
}

#else

std::filesystem::path userDataFolder() {
    const std::filesystem::path data = xdgFolder("XDG_DATA_HOME", ".local/share");
    return data.empty() ? std::filesystem::path() : data / "zdecomp";
}

std::filesystem::path logFolder() {
    const std::filesystem::path state = xdgFolder("XDG_STATE_HOME", ".local/state");
    return state.empty() ? std::filesystem::path() : state / "zdecomp" / "logs";
}

#endif

}  // namespace Gear

#endif  // !__APPLE__
