// Console: the other half of building ZOMBI.exe with the GUI subsystem (-mwindows, Platform/Windows.cmake). A console-
// subsystem program always opens a black console window beside the game when it is started from Explorer; a GUI one never
// does, but it also has no terminal: `ZOMBI.exe --list-switches` run from cmd would print nothing. attachParentConsole gives
// it the terminal it was started from, the standard trick for a program that is both:
//
//   AttachConsole(ATTACH_PARENT_PROCESS)   joins the parent's console, if it has one (a start from Explorer has none: the call
//                                          fails and nothing happens, no window opens)
//   freopen("CONOUT$"), SetStdHandle       only for a stream that has no handle: a redirected one (`> file`, `| more`) keeps its
//                                          own, so the redirection still works
//
// What cannot be fixed: cmd.exe does not wait for a GUI program, so the prompt comes back at once and the text appears after it
// (`start /wait ZOMBI.exe --list-switches`, or redirecting the output, avoids that). The log file is written either way
// (Gear/Logging/LogFile.h). Ours, not the original's. Unverified on Windows itself: compiled with mingw-w64 and run under Wine
// (tools/package_windows.sh).

#include "Platform/Windows/Console.h"

#include <windows.h>

#include <io.h>

#include <cstdio>

namespace Host::Platform {

namespace {

// A standard handle the process was started without: none at all, or an invalid one
bool missing(DWORD which) {
    const HANDLE handle = GetStdHandle(which);
    return handle == nullptr || handle == INVALID_HANDLE_VALUE;
}

// Points one C stream at the attached console, and the Win32 standard handle with it (children, and code that calls
// GetStdHandle, then agree with the stream)
void pointAtConsole(DWORD which, FILE* stream, const char* device, const char* mode) {
    if (!missing(which)) return;
    if (!std::freopen(device, mode, stream)) return;
    SetStdHandle(which, reinterpret_cast<HANDLE>(_get_osfhandle(_fileno(stream))));
}

}  // namespace

void attachParentConsole() {
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;  // no terminal behind it: started from Explorer

    pointAtConsole(STD_INPUT_HANDLE, stdin, "CONIN$", "r");
    pointAtConsole(STD_OUTPUT_HANDLE, stdout, "CONOUT$", "w");
    pointAtConsole(STD_ERROR_HANDLE, stderr, "CONOUT$", "w");
}

}  // namespace Host::Platform
