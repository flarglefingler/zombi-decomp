#include "Platform/Platform.h"

#include <mach-o/dyld.h>

#include <cstdlib>

#include "Gear/Types.h"

namespace Host::Platform {

std::filesystem::path executableDir() {
    char buffer[4096];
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

}  // namespace Host::Platform
