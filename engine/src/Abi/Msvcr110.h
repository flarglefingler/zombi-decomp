#pragma once

#include "Gear/Types.h"

// Msvcr110: msvcr110::Interface [I], the Visual C++ 2012 C runtime's rand(), which ZOMBI.exe and
// Rabbids.win32.f.dll both import from the one MSVCR110.DLL, so the calling thread's generator
// (_holdrand, 1 at the thread's start) is shared by the engine's and the gamecode's callers. The
// engine and the gamecode library are two images here with no common C runtime state, so the
// engine keeps the state (core::crtRand) and hands this to the gamecode under a name of ours. The
// original asks no such interface (the import resolves in the loader): docs/deviations.md T335.
namespace msvcr110 {

class Interface {
public:
    // rand(): holdrand = holdrand × 214013 + 2531011, bits 16..30 of it
    virtual i32 rand() = 0;

protected:
    ~Interface() = default;
};

}  // namespace msvcr110
