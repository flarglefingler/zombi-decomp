// ZD_LOOT_TRACE's output (loot_trace.h).
#include "Rabbids/Gameplay/Loot/loot_trace.h"

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Rabbids/Library/Interfaces.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace Rabbids::loot_trace {

namespace {

u32 g_frame = 0;

f64 wallSeconds() {
    static const auto start = std::chrono::steady_clock::now();
    return std::chrono::duration<f64>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace

bool on() {
    static const bool enabled = [] {
        const char* v = Gear::switchGet("ZD_LOOT_TRACE");
        return v && *v && std::strcmp(v, "0") != 0;
    }();

    return enabled;
}

void tick() {
    if (on()) ++g_frame;
}

void line(const char* format, ...) {
    if (!on()) return;
    char text[640];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::trace(Gear::Channel::Loot, "loot-trace f=%u t=%.3f dt=%.1fms wall=%.3f %s\n", g_frame, f64(ai.TIME_Get()),
                f64(ai.TIME_GetDT()) * 1000.0, wallSeconds(), text);
    std::fflush(stdout);
}

}  // namespace Rabbids::loot_trace
