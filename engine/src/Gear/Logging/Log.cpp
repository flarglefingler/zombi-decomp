#include "Gear/Logging/Log.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace core {

const DebugTraces& debugTraces() {
    static const DebugTraces traces = [] {
        DebugTraces t;
        t.scr = std::getenv("ZD_SCR_TRACE") != nullptr;
        if (const char* rule = std::getenv("ZD_SCR_TRACE_RULE")) t.scrRule = rule;
        t.eve = std::getenv("ZD_EVE_TRACE") != nullptr;
        t.bink = std::getenv("ZD_BINK_INFO") != nullptr;
        t.fireLocalize = std::getenv("ZD_FIRE_LOCALIZE_TRACE") != nullptr;
        t.unloaded = std::getenv("ZD_LOG_UNLOADED") != nullptr;

        return t;
    }();

    return traces;
}

std::string format(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    va_list copy;
    va_copy(copy, args);
    int n = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    std::vector<char> buf(n > 0 ? n + 1 : 1);
    std::vsnprintf(buf.data(), buf.size(), fmt, args);
    va_end(args);

    return std::string(buf.data());
}

void log(LogLevel level, const char* fmt, ...) {
    static const char* const prefixes[] = {"", "warning: ", "error: "};
    std::fputs(prefixes[static_cast<int>(level)], stderr);
    va_list args;
    va_start(args, fmt);
    std::vfprintf(stderr, fmt, args);
    va_end(args);
    std::fputc('\n', stderr);
}

}  // namespace core
