#pragma once

#include "Gear/Logging/LogSink.h"
#include "Gear/Types.h"

// Library: how the engine starts the gamecode library (docs/recon.md, Engine <-> gamecode contract). The
// exe loads each AI library (0x61F240, "Loading dynamic libraries [ai::Manager::LoadContext::
// firstTime]") and calls its one export, "%s_Library_start" for the library "rabbids"
// ("%s::Library"): Rabbids.win32.f.dll's rabbids_Library_start (0x1000C320). That asks the
// engine's registry for the interfaces it needs by name (44 in the original) and keeps each in a
// global. This header holds the registry the library asks (InterfaceRegistry), the context the exe
// passes the start function (LibraryContext) and the start function's type and export name.

// The engine's interface registry (the context's first field). [I] Its class and method names
// aren't known.
class InterfaceRegistry {
public:
    // vt+0x20: the interface registered under `name` ("ai::EngineInterface",
    // "physics::Interface", "reflx::ClassRegistratorInterface", ...), null if none. [I] The
    // original returns a registry entry the DLL takes the interface from (+0 then +0xC).
    virtual void* interfaceGet(const char* name) = 0;

protected:
    ~InterfaceRegistry() = default;
};

// What the exe passes the start function (its second argument). [I] Its +8, which the DLL keeps
// in 0x10356328 and passes back when it registers its classes, isn't mirrored.
struct LibraryContext {
    InterfaceRegistry* registry = nullptr;  // +0 (the DLL keeps it in 0x1039A0C4)
    const void* library = nullptr;             // +4: the DLL writes its own descriptor here (0x1039A0A8)
};

// How the library marks its three exports (rabbids_Library_start, rabbids_Log_attach, rabbidsToolsGet; everything else of the
// library is hidden: CMakeLists.txt): visibility "default" under -fvisibility=hidden on macOS and Linux, dllexport on Windows
// (where the attribute is the only way to put a symbol in the DLL's export table)
#if defined(_WIN32)
#define ABI_LIBRARY_EXPORT __declspec(dllexport)
#else
#define ABI_LIBRARY_EXPORT __attribute__((visibility("default")))
#endif

// The export, extern "C": returns 0 (the DLL always does). The first argument isn't read.
using LibraryStartFn = int (*)(void* unused, LibraryContext* context);
constexpr const char* kRabbidsLibraryStart = "rabbids_Library_start";

// Ours (the exe has nothing like it): the gamecode library is a second copy of Gear, so the engine hands it, before it
// calls the start function, the function that takes a log record (Gear/Logging/LogSink.h, setLogForward): the library's
// log lines then go to the engine's sinks, with the run's levels and its log file. extern "C", optional.
using LogAttachFn = void (*)(void (*forward)(const Gear::LogRecord& record));
constexpr const char* kRabbidsLogAttach = "rabbids_Log_attach";
