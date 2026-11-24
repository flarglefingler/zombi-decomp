#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Module.h"
#include "Gear/Types.h"

// Log: how the engine and the gamecode write their lines (the hub header of Gear/Logging). Every line is a record handed
// to the sinks (LogSink.h): the console sink writes the text to stderr exactly as it always has, the file sink of a
// windowed run keeps a copy (LogFile.h), and the modules' levels (Module.h, ZD_LOG) decide what a sink takes.
//  - log and LOG_INFO / LOG_WARN / LOG_ERROR: plain lines with an optional "warning: " / "error: " prefix, under a
//    Module when the call gives one (tools/assign_log_modules.py: the module of the file's folder).
//  - logCoded and codedLine: the coded lines LyN prints when it complains ("[Tag]SEV####: text"), by the tag's text or by
//    the Module that has it.
//  - installFatalHandler and isolateUserFolders: the offline entry points' answer to an uncaught exception, and the
//    guard that keeps them away from the player's real saves and config.
//  - nanTraceCheck (nanTraceOn, allFinite, nanTraceReport): the ZD_NAN_TRACE debug switch that reports a non-finite
//    position or matrix with the call stack (docs/engine.md, Debug variables).
// Was: log.h / log.cpp, fatal.h / fatal.cpp, nan_trace.h. Specified by docs/after-finishing/lyn-log-codes.md and
// docs/after-finishing/wave8-logging-parity.md.

namespace Gear {

enum class LogLevel { Info, Warn, Error };

// A plain line: filed under Module::Host, or under `module` when the call names one. The macros below are the only
// spelling: LOG_INFO("text %d", n) or LOG_INFO(Gear::Module::K3D, "text %d", n); the module only says where the line
// belongs (ZD_LOG's levels, the file sink), never what it writes.
void log(LogLevel level, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void log(LogLevel level, Module module, const char* fmt, ...) __attribute__((format(printf, 3, 4)));

// The coded lines LyN prints when it complains (docs/after-finishing/lyn-log-codes.md): "[Tag]SEV####: text", the
// severity one of MSG, WAR, ERR, FAT and the code four digits. A LyN key in the text is "$k%08X". The original's lines
// keep its tag, code and text exactly; the lines of the port itself take the codes 9000 to 9999 (the original uses none
// there), so a line is recognisably the original's or ours. LOG_INFO / LOG_WARN / LOG_ERROR stay for text that has no
// code. Written to stderr, one line with the newline. Severity is Module.h's.

// "[Tag]SEV####: text" (no newline): what logCoded writes
std::string codedLine(const char* tag, Severity severity, int code, const char* text);
std::string codedLine(Module module, Severity severity, int code, const char* text);

// The tag's text is written as given and the line filed under the module that has the tag (Module::Host for a tag no
// module has); the Module form writes the module's own spelling
void logCoded(const char* tag, Severity severity, int code, const char* fmt, ...) __attribute__((format(printf, 4, 5)));
void logCoded(Module module, Severity severity, int code, const char* fmt, ...) __attribute__((format(printf, 4, 5)));

}  // namespace Gear

#define LOG_INFO(...) ::Gear::log(::Gear::LogLevel::Info, __VA_ARGS__)
#define LOG_WARN(...) ::Gear::log(::Gear::LogLevel::Warn, __VA_ARGS__)
#define LOG_ERROR(...) ::Gear::log(::Gear::LogLevel::Error, __VA_ARGS__)

namespace Gear {

// The command-line tools' and the headless mode's answer to an uncaught exception: print what was
// thrown and exit with status 3. Without it the exception aborts the process, which makes macOS
// show its "quit unexpectedly" window (it takes the screen, and a bad argument in a scripted run is
// all it takes). The windowed game doesn't install it: a crash there should leave its report.
void installFatalHandler();

// The offline entry points (headless mode, the tools, a screenshot or front-end-play run) must never write the
// player's real saves or config: when ZD_SAVE_DIR / ZD_CONFIG_DIR are unset they are pointed at a fresh temporary
// folder (removed at exit), with one line on stderr. installFatalHandler calls it, so every such entry point has it.
// To read the real saves from a tool, set ZD_SAVE_DIR to the real folder explicitly.
void isolateUserFolders();

// ZD_NAN_TRACE=1 (a debug switch of ours): the writers of positions and matrices report a non-finite value to stderr
// with the call stack; ZD_NAN_TRAP=1 also aborts there (for a debugger). Used to find where a NaN position enters
// (docs/engine.md, Debug variables).
inline bool nanTraceOn() {
    static const bool on = Gear::switchGet("ZD_NAN_TRACE") != nullptr;
    return on;
}

// True when all `n` floats of `v` are finite (neither infinite nor NaN)
inline bool allFinite(const float* v, int n) {
    for (int i = 0; i < n; i++) {
        if (!std::isfinite(v[i])) return false;
    }

    return true;
}

// Writes the first 16 of the `n` values and the call stack (at most 24 frames) as the NanTrace channel (Trace.h: the text
// to stderr); aborts when ZD_NAN_TRAP is set.
void nanTraceReport(const char* what, const float* v, int n);

// Reports `v` (n floats) when any is not finite
inline void nanTraceCheck(const char* what, const float* v, int n) {
    if (nanTraceOn() && !allFinite(v, n)) nanTraceReport(what, v, n);
}

}  // namespace Gear
