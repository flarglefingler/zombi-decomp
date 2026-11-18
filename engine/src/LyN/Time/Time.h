#pragma once

#include "Gear/Types.h"

// TIME: the frame's dt (DAT_00D93A64), which the frame sets (0x469930 clamps it to 0.1666661 s,
// 1/60 on the first frame: the caller's job for now), and the game clock (DAT_00D93A58), which
// TIME_GetDT and TIME_Get read. (The namespace has an underscore because `time` is the C
// library's function.)
namespace LyN::Time {

// 0x469930's bookkeeping: the frame's dt, and the clock: on the first frame the system clock
// (0x462670: seconds since start-up), then + dt each frame (unless paused, DAT_00D93A6C).
// [I] The clock starts at 0 here.
void frame(f32 dt);

f32 TIME_GetDT();  // 0x6773F0
f32 TIME_Get();    // 0x677430

// 1613, 0x6771C0: the clock is at least `duration` past `since` (duration <= clock − since)
i64 TIME_Elapsed(f32 since, f32 duration);

}  // namespace LyN::Time

namespace LyN::Script {
class Registry;
}

namespace LyN::Time {

// TIME_GetDT and TIME_Get's stack wrappers, which 0x657520 registers for the scripts
void scrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::Time
