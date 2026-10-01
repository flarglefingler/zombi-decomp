#include "time/time.h"

namespace time_ {

namespace {
f32 g_dt = 0;       // DAT_00D93A64
f32 g_clock = 0;    // DAT_00D93A58
bool g_first = true;
}

void frame(f32 dt) {
    g_dt = dt;
    if (g_first) {
        g_clock = 0.0f;  // (the system clock, 0x462670)
        g_first = false;
    } else {
        g_clock = g_clock + g_dt;
    }
}

f32 TIME_GetDT() { return g_dt; }

f32 TIME_Get() { return g_clock; }

i64 TIME_Elapsed(f32 since, f32 duration) { return duration <= g_clock - since ? 1 : 0; }

}  // namespace time_
