// Platform's folders on Linux (Platform.h): where the program keeps its parts and where the user's own files go. The package
// is one folder (docs/after-finishing/windows-linux-port.md): ZOMBI, librabbids.so (the gamecode) and FFmpeg's libraries side
// by side (the program's run path is $ORIGIN), and resources/ beside them (the shader libraries and, once `zombi_data` has
// cloned it, the game's Data). A Data folder next to ZOMBI is found too. The user's folder is $XDG_DATA_HOME/zdecomp (else
// ~/.local/share/zdecomp), its log files $XDG_STATE_HOME/zdecomp/logs (else ~/.local/state/zdecomp/logs): Gear/Core/Portable.h.
// Ours, not the original's. Unverified: written for glibc and the usual /proc, cross-compiled with clang against a Debian sysroot, never run.

#include <unistd.h>

#include <cstdlib>
#include <vector>

#include "Gear/Core/Portable.h"
#include "Platform/Platform.h"

namespace Host::Platform {

namespace {

// /proc/self/exe's target, whatever its length (readlink does not say when it truncates: a result as long as the buffer
// means the buffer was too small, and doubles it)
std::filesystem::path executablePath() {
    std::vector<char> buffer(4096);
    while (true) {
        const ssize_t length = readlink("/proc/self/exe", buffer.data(), buffer.size());
        if (length <= 0) return {};
        if (size_t(length) < buffer.size()) return std::filesystem::path(std::string(buffer.data(), size_t(length)));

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

// "The folder ZOMBI.app sits in": here the program's own folder, so a Data folder placed beside ZOMBI is found
std::filesystem::path bundleParentDir() { return executableDir(); }

std::filesystem::path userDataDir() { return Gear::userDataFolder(); }

std::filesystem::path logDir() { return Gear::logFolder(); }

}  // namespace Host::Platform
