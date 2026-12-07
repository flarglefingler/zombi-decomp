#pragma once

#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#include <stdlib.h>  // _putenv_s
#else
#include <pthread.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
#endif

// Portable (header): the few operating-system calls the base code makes that Windows spells differently from macOS
// and Linux. One function each, behind the same name on every OS; on macOS and Linux each is the POSIX call it
// replaced, inline (the object code of the macOS build is the one it was). Nothing in the original: the exe is a
// Windows program and calls the Windows API directly. docs/after-finishing/windows-linux-port.md.
//   printable          a path for printf's %s through .c_str() (a wchar_t* on Windows)
//   localTimeOf        std::tm of a time in the local zone (localtime_r; Windows' localtime_s)
//   setEnvironment     set an environment variable of this process (setenv; Windows' _putenv_s)
//   isMainThread       whether the calling thread is the one that started the process (pthread_main_np on macOS; on
//                      Linux the thread id equal to the process id; on Windows the thread that ran the program's static
//                      initialisation, which is an executable's main thread: Portable.cpp)
//   userDataFolder     Windows and Linux only (macOS spells ~/Library/Application Support/zdecomp in its own file): the
//                      folder for the game's own files, saves and config. Windows: the Known Folder RoamingAppData
//                      (%APPDATA%) + zdecomp; Linux: $XDG_DATA_HOME or ~/.local/share + zdecomp. Empty when the OS has no
//                      such folder (no HOME). Host::Platform::userDataDir is this on those OSes; LyN/SaveGame takes its
//                      default from it.
//   logFolder          the folder for log files: Windows: RoamingAppData (%APPDATA%) + zdecomp/logs, beside the saves; Linux: $XDG_STATE_HOME or
//                      ~/.local/state + zdecomp/logs. Empty likewise. Host::Platform::logDir.
//   makeTempFolder     Windows only (mkdtemp is the POSIX call): a new, empty folder with an unpredictable name in the
//                      temporary folder
//   backtraceLines     Windows only (execinfo's backtrace is the POSIX call): the call stack of the caller as text
//                      lines, up to `limit`, as CaptureStackBackTrace's addresses without symbols

namespace Gear {

// A path to hand to printf's %s through `.c_str()`: std::filesystem::path::c_str() is a wchar_t* on Windows, so there it is the
// path as a narrow (UTF-8) string, kept alive to the end of the statement; elsewhere the path itself, whose c_str() is char*
#ifdef _WIN32
inline std::string printable(const std::filesystem::path& path) { return path.string(); }
#else
inline const std::filesystem::path& printable(const std::filesystem::path& path) { return path; }
#endif

inline bool localTimeOf(const std::time_t& seconds, std::tm& out) {
#ifdef _WIN32
    return localtime_s(&out, &seconds) == 0;
#else
    return localtime_r(&seconds, &out) != nullptr;
#endif
}

inline void setEnvironment(const char* name, const char* value) {
#ifdef _WIN32
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

#ifndef __APPLE__
std::filesystem::path userDataFolder();
std::filesystem::path logFolder();
#endif

#ifdef _WIN32
bool isMainThread();

// The new folder's path, empty when none could be made. `prefix` is the folder's name up to the random part.
std::string makeTempFolder(const std::string& prefix);

std::vector<std::string> backtraceLines(int limit);
#elif defined(__APPLE__)
inline bool isMainThread() { return pthread_main_np() != 0; }
#else
inline bool isMainThread() { return ::syscall(SYS_gettid) == ::getpid(); }
#endif

}  // namespace Gear
