#pragma once

#include "core/types.h"

// TIME: the frame's dt (DAT_00D93A64), which the frame sets (0x469930 clamps it to 0.1666661 s,
// 1/60 on the first frame: the caller's job for now) and TIME_GetDT reads. (The namespace has
// an underscore because `time` is the C library's function.)
namespace time_ {

void setDT(f32 dt);

f32 TIME_GetDT();  // 0x6773F0

}  // namespace time_
