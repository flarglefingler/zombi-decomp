#pragma once

// PosixShim (header): the POSIX calls the zd_dump checks make that Windows lacks, so a check source is the same on every OS
// (docs/after-finishing/windows-linux-port.md). On macOS and Linux this is <unistd.h>; on Windows (mingw-w64) it gives the
// three names the checks use that the C runtime spells with an underscore or leaves out: pipe, setenv, unsetenv. (A check
// that forks a child process has no Windows form and is compiled out there: AssertCheck.cpp, LogSinksCheck.cpp.) Ours, not
// the original's; the zd_dump checks are a tool of the port.

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stdlib.h>

#include <sys/types.h>

// A pipe whose buffer holds what a check writes before it reads (the checks read after the call, in one thread)
inline int pipe(int ends[2]) { return _pipe(ends, 1 << 20, _O_BINARY); }

inline int setenv(const char* name, const char* value, int) { return _putenv_s(name, value); }

// An empty value removes the variable from the environment (_putenv_s)
inline int unsetenv(const char* name) { return _putenv_s(name, ""); }
#else
#include <unistd.h>
#endif
