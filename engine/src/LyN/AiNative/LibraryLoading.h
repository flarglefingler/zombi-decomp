#pragma once

#include <string>
#include <unordered_map>

#include "Abi/Library.h"
#include "Abi/AiFunctionTable.h"

// LibraryLoading (header): Library, InterfaceRegistryImplementation.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   library.h                          Library
//   interface_registry.h               InterfaceRegistryImplementation
//   function_table.h                   (no class of its own)

namespace LyN::AiNative {

// The gamecode library as the exe loads it (0x61F240, "Loading dynamic libraries"): a dynamic
// library next to the executable (librabbids.dylib for Rabbids.win32.f.dll; in ZOMBI.app, the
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
// (Actions/ActionNatives.h, Dynamics/DynamicsModifier.h, Skeleton/Skeleton.h, Objects/ObjectNatives.h, Math/Float.h, Camera/View.h, Input/Input.h,
// Time/Time.h); this is the one place they're registered.
const ::ai::AIFunctionTable& functionTable();

}  // namespace LyN::AiNative
