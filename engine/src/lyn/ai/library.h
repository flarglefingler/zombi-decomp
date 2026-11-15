#pragma once

#include <string>

#include "abi/library.h"

// The gamecode library as the exe loads it (0x61F240, "Loading dynamic libraries"): a dynamic
// library next to the executable (librabbids.dylib for Rabbids.win32.f.dll; in ZOMBI.app, the
// bundle's Contents/Frameworks), whose rabbids_Library_start is called with the engine's interface
// registry. It stays loaded for the process's life.
namespace ai {

class Library {
public:
    // Loads `fileName` from the executable's library folder and starts it. Throws core::LoadError.
    Library(const std::string& fileName, zd_InterfaceRegistry& registry);

    // Another of the library's exports, null if it has none (the tools' zd_rabbids_ToolsGet).
    void* symbol(const char* name) const;

private:
    void* handle_ = nullptr;
};

}  // namespace ai
