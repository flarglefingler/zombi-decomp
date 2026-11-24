// Platform's folders on macOS (Platform.h): where ZOMBI.app keeps its parts (docs/engine.md, The ZOMBI app) and
// where the user's own files go. The executable is in Contents/MacOS, the shader libraries and the cloned game Data in
// Contents/Resources, the gamecode and FFmpeg libraries in Contents/Frameworks; the user's folder is
// ~/Library/Application Support/zdecomp and its log files ~/Library/Logs/ZOMBI.
// Was: App/bundle.cpp (executableDir, resourcesDir, bundleParentDir) and the path of App/data_folder.cpp (userDataDir).

#include "Platform/Platform.h"

#include <mach-o/dyld.h>

#include <cstdlib>

#include "Gear/Types.h"

namespace Host::Platform {

namespace {

constexpr u32 kExecutablePathCapacity = 4096;  // the buffer _NSGetExecutablePath fills (it tells the size it needs)

}  // namespace

std::filesystem::path executableDir() {
    char buffer[kExecutablePathCapacity];
    u32 size = sizeof(buffer);
    if (_NSGetExecutablePath(buffer, &size) != 0) return ".";

    return std::filesystem::canonical(buffer).parent_path();
}

std::filesystem::path resourcesDir() {
    const std::filesystem::path contents = executableDir().parent_path();
    return contents / "Resources";
}

std::filesystem::path bundleParentDir() {
    const std::filesystem::path contents = executableDir().parent_path();
    const std::filesystem::path bundle = contents.parent_path();
    return bundle.parent_path();
}

std::filesystem::path userDataDir() {
    const char* home = std::getenv("HOME");
    if (!home) return {};

    return std::filesystem::path(home) / "Library/Application Support/zdecomp";
}

std::filesystem::path logDir() {
    const char* home = std::getenv("HOME");
    if (!home) return {};

    return std::filesystem::path(home) / "Library/Logs/ZOMBI";
}

}  // namespace Host::Platform
