#include "core/log.h"

#include <cstdarg>
#include <cstdio>
#include <vector>

namespace core {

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
