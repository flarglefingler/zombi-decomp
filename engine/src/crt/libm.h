#pragma once

#include "core/types.h"

// The C runtime's single-precision maths the exe imports from MSVCR90 (the SSE2 entry points
// __libm_sse2_powf, _sinf and _cosf, called through the thunks at 0xAA20AE, 0xAA2080 and 0xAA20CC
// with their arguments in XMM0 and XMM1). [I] The CRT's own code isn't in the exe: these are our
// own, computed in double precision from IEEE operations only (no system libm) and rounded once to
// float, so they repeat bit for bit on any machine and give the correctly rounded result, which the
// CRT's agree with except where its own rounding differs (docs/deviations.md #9). MOTION's
// damping (0x724D90, the solver's 0x90D210) and its rotations (0x8E7FE0) use them.
namespace crt {

f32 libm_sse2_powf(f32 x, f32 y);
f32 libm_sse2_sinf(f32 x);
f32 libm_sse2_cosf(f32 x);

}  // namespace crt
