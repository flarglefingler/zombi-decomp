#pragma once

#include <string>
#include <unordered_map>

#include "Abi/AiFunctionTable.h"
#include "Abi/Library.h"

// LibraryLoading (header): how the engine loads the gamecode library and what it hands it.
//   Library                            loads the gamecode dynamic library (0x61F240) and calls its start function
//   InterfaceRegistryImplementation    the registry of named engine interfaces the library asks for when it starts
//   functionTable()                    the AI function table: every native the engine implements, at its ABI index
// docs/engine.md (The ZOMBI app, where the library lives), docs/conventions.md (the boundary), data/abi_map.csv (the table).
// Was: library.h (Library), interface_registry.h (InterfaceRegistryImplementation), function_table.h (functionTable)

namespace LyN::AiNative {

// The file name the gamecode library has on this operating system (CMake names the `rabbids` target's file the same way:
// CMakeLists.txt): Rabbids.win32.f.dll's counterpart
// (a macro, so a message can join the name to its text as a literal, as it always did)
#if defined(_WIN32)
#define GAMECODE_LIBRARY_FILE "rabbids.dll"
#elif defined(__APPLE__)
#define GAMECODE_LIBRARY_FILE "librabbids.dylib"
#else
#define GAMECODE_LIBRARY_FILE "librabbids.so"
#endif

// The gamecode library as the exe loads it (0x61F240, "Loading dynamic libraries"): a dynamic
// library next to the executable (librabbids.dylib, librabbids.so or rabbids.dll for Rabbids.win32.f.dll; in ZOMBI.app, the
// bundle's Contents/Frameworks), whose rabbids_Library_start is called with the engine's interface
// registry. It stays loaded for the process's life.
class Library {
public:
    // Loads `fileName` from the executable's library folder and starts it. Throws core::LoadError.
    Library(const std::string& fileName, InterfaceRegistry& registry);

    // Another of the library's exports, null if it has none (the tools' rabbidsToolsGet).
    void* symbol(const char* name) const;

private:
    void* handle_ = nullptr;
};

// The engine's interface registry (Abi/Library.h): the interfaces an AI library can ask for by
// name when it starts ("ai::EngineInterface", "physics::Interface",
// "reflx::ClassRegistratorInterface").
class InterfaceRegistryImplementation final : public InterfaceRegistry {
public:
    void add(const std::string& name, void* iface) { interfaces_[name] = iface; }
    void* interfaceGet(const char* name) override;

private:
    std::unordered_map<std::string, void*> interfaces_;
};

// The AI function table the engine hands the gamecode (ai::EngineInterface vt+0xC): every native
// the engine implements, at its ABI index; the rest null. The natives live with their modules
// (Actions/ActionNatives.h, Dynamics/DynamicsModifier.h, Skeleton/Skeleton.h, Objects/ObjectNatives.h, Math/Float.h,
// Camera/View.h, Input/Input.h, Time/Time.h); this is the one place they're registered.
const ::ai::AIFunctionTable& functionTable();

}  // namespace LyN::AiNative
