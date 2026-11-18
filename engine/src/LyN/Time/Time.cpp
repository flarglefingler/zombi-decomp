#include "Time/Time.h"

#include "Script/Evaluator.h"
#include "Script/Registry.h"

namespace LyN::Time {

namespace {

// The script words of the two natives (0x657520 registers them): TIME_GetDT and TIME_Get.
constexpr u32 kScriptWordGetDeltaTime = 0x1BEF0000;
constexpr u32 kScriptWordGet = 0x1BEE0000;

f32 g_frameDt = 0;    // DAT_00D93A64
f32 g_gameClock = 0;  // DAT_00D93A58
bool g_firstFrame = true;

}  // namespace

void frame(f32 dt) {
    g_frameDt = dt;
    if (g_firstFrame) {
        g_gameClock = 0.0f;  // (the system clock, 0x462670)
        g_firstFrame = false;
    } else {
        g_gameClock = g_gameClock + g_frameDt;
    }
}

f32 TIME_GetDT() { return g_frameDt; }

f32 TIME_Get() { return g_gameClock; }

i64 TIME_Elapsed(f32 since, f32 duration) { return duration <= g_gameClock - since ? 1 : 0; }

void scrRegister(LyN::Script::Registry& registry) {
    // 0x6773F0: TIME_GetDT, DAT_00D93A64: the frame's dt
    registry.add(kScriptWordGetDeltaTime, [](LyN::Script::Evaluator& evaluator) {
        evaluator.pushFloat(evaluator.frameDt());
        return LyN::Script::NativeResult{};
    });

    // 0x677430: TIME_Get, DAT_00D93A58
    registry.add(kScriptWordGet, [](LyN::Script::Evaluator& evaluator) {
        evaluator.pushFloat(TIME_Get());
        return LyN::Script::NativeResult{};
    });
}

}  // namespace LyN::Time
