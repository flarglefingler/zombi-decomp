// Platform's folders on Windows (Platform.h): where the program keeps its parts and where the user's own files go. The
// package is one folder (docs/after-finishing/windows-linux-port.md): ZOMBI.exe, rabbids.dll (the gamecode) and FFmpeg's DLLs
// side by side, and resources/ beside them (the shader libraries and, once `zombi_data` has cloned it, the game's Data).
// A Data folder next to ZOMBI.exe is found too. The user's folder is the Known Folder RoamingAppData (%APPDATA%)\zdecomp, its log
// files %APPDATA%\zdecomp\logs, beside them (Gear/Core/Portable.h).
// Ours, not the original's. Unverified: compiled with mingw-w64, never run on Windows.

#include <windows.h>

#include <vector>

#include "Gear/Core/Portable.h"
#include "Platform/Platform.h"

namespace Host::Platform {

namespace {

// The program's path, whatever its length (GetModuleFileNameW truncates and says so; the buffer doubles until it fits)
std::filesystem::path executablePath() {
    std::vector<wchar_t> buffer(MAX_PATH);
    while (true) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), DWORD(buffer.size()));
        if (length == 0) return {};
        if (length < buffer.size()) return std::filesystem::path(std::wstring(buffer.data(), length));

        buffer.resize(buffer.size() * 2);
    }
}

}  // namespace

std::filesystem::path executableDir() {
    const std::filesystem::path path = executablePath();
    if (path.empty()) return ".";

    std::error_code error;
    const std::filesystem::path real = std::filesystem::canonical(path, error);
    return (error ? path : real).parent_path();
}

std::filesystem::path resourcesDir() { return executableDir() / "resources"; }

// "The folder ZOMBI.app sits in": here the program's own folder, so a Data folder placed beside ZOMBI.exe is found
std::filesystem::path bundleParentDir() { return executableDir(); }

std::filesystem::path userDataDir() { return Gear::userDataFolder(); }

std::filesystem::path logDir() { return Gear::logFolder(); }

}  // namespace Host::Platform
