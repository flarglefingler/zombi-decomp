#include "ai/library.h"

#include <dlfcn.h>

#include <filesystem>

#include "core/log.h"

namespace ai {

namespace {
// The folder of the executable this engine is linked into.
std::filesystem::path executableDir() {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<const void*>(&executableDir), &info) || !info.dli_fname) return ".";
    std::error_code ec;
    const std::filesystem::path p = std::filesystem::canonical(info.dli_fname, ec);
    return ec ? std::filesystem::path(".") : p.parent_path();
}
}  // namespace

Library::Library(const std::string& fileName, zd_InterfaceRegistry& registry) {
    const std::string path = (executableDir() / fileName).string();
    handle_ = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle_) throw core::LoadError(core::format("%s: %s", path.c_str(), dlerror()));
    const auto start = reinterpret_cast<zd_LibraryStartFn>(dlsym(handle_, kRabbidsLibraryStart));
    if (!start) throw core::LoadError(core::format("%s: no %s", path.c_str(), kRabbidsLibraryStart));
    zd_LibraryContext context;
    context.registry = &registry;
    start(nullptr, &context);
}

void* Library::symbol(const char* name) const { return dlsym(handle_, name); }

}  // namespace ai
