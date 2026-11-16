#pragma once

#include <optional>
#include <string>

#include "Gear/Core/Types.h"

namespace core {

enum class LogLevel { Info, Warn, Error };

void log(LogLevel level, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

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

}  // namespace core

#define LOG_INFO(...) ::core::log(::core::LogLevel::Info, __VA_ARGS__)
#define LOG_WARN(...) ::core::log(::core::LogLevel::Warn, __VA_ARGS__)
#define LOG_ERROR(...) ::core::log(::core::LogLevel::Error, __VA_ARGS__)
