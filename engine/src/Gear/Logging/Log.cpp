#include "Gear/Logging/Log.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "Gear/Logging/DebugSwitches.h"

namespace Gear {

const DebugTraces& debugTraces() {
    static const DebugTraces traces = [] {
        DebugTraces t;
        t.scr = Gear::switchGet("ZD_SCR_TRACE") != nullptr;
        if (const char* rule = Gear::switchGet("ZD_SCR_TRACE_RULE")) t.scrRule = rule;
        t.eve = Gear::switchGet("ZD_EVE_TRACE") != nullptr;
        t.bink = Gear::switchGet("ZD_BINK_INFO") != nullptr;
        t.fireLocalize = Gear::switchGet("ZD_FIRE_LOCALIZE_TRACE") != nullptr;
        t.unloaded = Gear::switchGet("ZD_LOG_UNLOADED") != nullptr;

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

std::string codedLine(const char* tag, Severity severity, int code, const char* text) {
    static const char* const names[] = {"MSG", "WAR", "ERR", "FAT"};
    return format("[%s]%s%04d: %s", tag, names[static_cast<int>(severity)], code, text);
}

void logCoded(const char* tag, Severity severity, int code, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    va_list copy;
    va_copy(copy, args);
    const int length = std::vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    std::vector<char> text(length > 0 ? size_t(length) + 1 : 1);
    std::vsnprintf(text.data(), text.size(), fmt, args);
    va_end(args);

    std::fprintf(stderr, "%s\n", codedLine(tag, severity, code, text.data()).c_str());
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

}  // namespace Gear
