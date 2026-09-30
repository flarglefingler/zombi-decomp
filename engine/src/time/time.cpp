#include "time/time.h"

namespace time_ {

namespace {
f32 g_dt = 0;  // DAT_00D93A64
}

void setDT(f32 dt) { g_dt = dt; }

f32 TIME_GetDT() { return g_dt; }

}  // namespace time_
