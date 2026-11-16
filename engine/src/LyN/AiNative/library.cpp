#include "AiNative/library.h"

#include <dlfcn.h>

#include <filesystem>

#include "Gear/Logging/Log.h"

namespace LyN::AiNative {

namespace {
// The folder of the executable this engine is linked into.
std::filesystem::path executableDir() {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<const void*>(&executableDir), &info) || !info.dli_fname) return ".";
    std::error_code ec;
    const std::filesystem::path p = std::filesystem::canonical(info.dli_fname, ec);

    return ec ? std::filesystem::path(".") : p.parent_path();
}

// Where the executable keeps its libraries: an app bundle's executable (ZOMBI.app's
// Contents/MacOS) keeps them in the bundle's Contents/Frameworks (docs/engine.md, The ZOMBI app),
// any other next to itself, as the exe keeps the DLL.
std::filesystem::path libraryDir() {
    const std::filesystem::path executable = executableDir();
    if (executable.filename() != "MacOS") return executable;

    const std::filesystem::path frameworks = executable.parent_path() / "Frameworks";
    std::error_code ec;
    return std::filesystem::is_directory(frameworks, ec) ? frameworks : executable;
}
}  // namespace

Library::Library(const std::string& fileName, InterfaceRegistry& registry) {
    const std::string path = (libraryDir() / fileName).string();
    handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle_) throw Gear::LoadError(Gear::format("%s: %s", path.c_str(), dlerror()));
    const auto start = reinterpret_cast<LibraryStartFn>(dlsym(handle_, kRabbidsLibraryStart));
    if (!start) throw Gear::LoadError(Gear::format("%s: no %s", path.c_str(), kRabbidsLibraryStart));
    LibraryContext context;
    context.registry = &registry;
    start(nullptr, &context);
}

void* Library::symbol(const char* name) const { return dlsym(handle_, name); }

}  // namespace LyN::AiNative
