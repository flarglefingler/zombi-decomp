#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <execinfo.h>
#include "Gear/Logging/DebugSwitches.h"

// ZD_NAN_TRACE=1 (a debug switch of ours): the writers of positions and matrices report a non-finite value to stderr
// with the call stack; ZD_NAN_TRAP=1 also aborts there (for a debugger). Used to find where a NaN position enters
// (docs/engine.md, Debug variables).
namespace Gear {

inline bool nanTraceOn() {
    static const bool on = Gear::switchGet("ZD_NAN_TRACE") != nullptr;
    return on;
}

inline bool allFinite(const float* v, int n) {
    for (int i = 0; i < n; i++)
        if (!std::isfinite(v[i])) return false;
    return true;
}

inline void nanTraceReport(const char* what, const float* v, int n) {
    std::fprintf(stderr, "nan-trace: %s non-finite:", what);
    for (int i = 0; i < n && i < 16; i++) std::fprintf(stderr, " %f", v[i]);
    std::fprintf(stderr, "\n");
    void* frames[24];
    const int count = backtrace(frames, 24);
    backtrace_symbols_fd(frames, count, 2);
    if (Gear::switchGet("ZD_NAN_TRAP")) std::abort();
}

// Reports `v` (n floats) when any is not finite
inline void nanTraceCheck(const char* what, const float* v, int n) {
    if (nanTraceOn() && !allFinite(v, n)) nanTraceReport(what, v, n);
}

}  // namespace Gear
