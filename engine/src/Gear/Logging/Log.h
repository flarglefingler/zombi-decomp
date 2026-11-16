#pragma once

#include <optional>
#include <string>

#include "Gear/Core/Types.h"

namespace Gear {

enum class LogLevel { Info, Warn, Error };

void log(LogLevel level, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

// The coded lines LyN prints when it complains (docs/after-finishing/lyn-log-codes.md): "[Tag]SEV####: text", the
// severity one of MSG, WAR, ERR, FAT and the code four digits. A LyN key in the text is "$k%08X". The original's lines
// keep its tag, code and text exactly; the lines of the port itself take the codes 9000 to 9999 (the original uses none
// there), so a line is recognisably the original's or ours. LOG_INFO / LOG_WARN / LOG_ERROR stay for text that has no
// code. Written to stderr, one line with the newline.
enum class Severity : u8 { Msg, Warning, Error, Fatal };

// "[Tag]SEV####: text" (no newline): what logCoded writes
std::string codedLine(const char* tag, Severity severity, int code, const char* text);

void logCoded(const char* tag, Severity severity, int code, const char* fmt, ...) __attribute__((format(printf, 4, 5)));

// The debug traces' switches (docs/engine.md, Debug environment variables), each read once from
// its environment variable at the first ask, so the frame's hot paths test a flag: ZD_SCR_TRACE
// (SCR rule flags and rule control, AI method calls, object take-ins), ZD_SCR_TRACE_RULE (each
// run of the rules whose name contains its text), ZD_EVE_TRACE (event tracks and the video frames
// they hand the renderer), ZD_BINK_INFO (zd_bink's clip details), ZD_FIRE_LOCALIZE_TRACE
// (FIRe's Localizer calls) and ZD_LOG_UNLOADED (each object a lookup by key doesn't find because
// no world of the level state loads it, once: wor::Objects::loaderHolds).
struct DebugTraces {
    bool scr = false;
    std::optional<std::string> scrRule;
    bool eve = false;
    bool bink = false;
    bool fireLocalize = false;
    bool unloaded = false;
};

const DebugTraces& debugTraces();

}  // namespace Gear

#define LOG_INFO(...) ::Gear::log(::Gear::LogLevel::Info, __VA_ARGS__)
#define LOG_WARN(...) ::Gear::log(::Gear::LogLevel::Warn, __VA_ARGS__)
#define LOG_ERROR(...) ::Gear::log(::Gear::LogLevel::Error, __VA_ARGS__)
