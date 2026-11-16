#include "Rabbids/UserInterface/Hud/string_format.h"

#include <cstdarg>
#include <cstdio>

namespace Rabbids {

std::string formatW(size_t size, size_t count, const char* format, ...) {
    char buffer[256];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    if (n < 0) return {};
    std::string s(buffer, size_t(n) < sizeof buffer ? size_t(n) : sizeof buffer - 1);

    // sizeOfBuffer > count: at most count characters (the CRT's truncation); otherwise the CRT
    // refuses a result that doesn't fit the buffer (an empty string, the invalid parameter
    // handler), which no caller here reaches
    if (count < size) {
        if (s.size() > count) s.resize(count);
    } else if (s.size() >= size) {
        s.clear();
    }

    return s;
}

}  // namespace Rabbids
