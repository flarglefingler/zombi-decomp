#pragma once

#include "core/types.h"

namespace core {

enum class LogLevel { Info, Warn, Error };

void log(LogLevel level, const char* fmt, ...) __attribute__((format(printf, 2, 3)));

}  // namespace core

#define LOG_INFO(...) ::core::log(::core::LogLevel::Info, __VA_ARGS__)
#define LOG_WARN(...) ::core::log(::core::LogLevel::Warn, __VA_ARGS__)
#define LOG_ERROR(...) ::core::log(::core::LogLevel::Error, __VA_ARGS__)
