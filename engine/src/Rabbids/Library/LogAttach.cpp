#include "Abi/Library.h"
#include "Gear/Logging/LogSink.h"

// LogAttach: the one export the gamecode library has that the original's DLL does not. The library links its own copy of Gear
// (the static library with hidden symbols), so the lines it writes would go to a sink list nobody configured. The engine hands
// it the function that takes a log record (LyN/AiNative/LibraryLoading.cpp, before it calls rabbids_Library_start; the name is
// Abi/Library.h's kRabbidsLogAttach), and from then on the library's lines go to the engine's sinks: the run's levels, its log
// file and its console (Gear/Logging/LogSink.h, setLogForward). Ours: the exe has nothing like it.
extern "C" ABI_LIBRARY_EXPORT void rabbids_Log_attach(void (*forward)(const Gear::LogRecord& record)) {
    Gear::setLogForward(forward);
}
