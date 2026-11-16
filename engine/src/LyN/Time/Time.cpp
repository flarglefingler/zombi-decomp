#include "Time/Time.h"

#include "Script/Evaluator.h"
#include "Script/Registry.h"

namespace LyN::Time {

namespace {
f32 g_dt = 0;       // DAT_00D93A64
f32 g_clock = 0;    // DAT_00D93A58
bool g_first = true;
}  // namespace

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

void scrRegister(LyN::Script::Registry& r) {
    r.add(0x1BEF0000, [](LyN::Script::Evaluator& e) {  // 0x6773F0: TIME_GetDT, DAT_00D93A64: the frame's dt
        e.pushFloat(e.frameDt());
        return LyN::Script::NativeResult{};
    });

    r.add(0x1BEE0000, [](LyN::Script::Evaluator& e) {  // 0x677430: TIME_Get, DAT_00D93A58
        e.pushFloat(TIME_Get());
        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::Time
