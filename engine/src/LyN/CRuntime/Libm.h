#pragma once

#include "Gear/Core/Types.h"

// The C runtime's maths the exe imports from MSVCR110 (the SSE2 entry points __libm_sse2_powf,
// _sinf, _cosf, _asinf, _acosf and the double _atan2, called through the thunks at 0xAA20AE, 0xAA2080,
// 0xAA20CC, 0xAA20EA, 0xAA20C6 and 0xAA229E with their arguments in XMM0 and XMM1). [I] The CRT's own code
// isn't in the exe: these are our own, computed in double precision from IEEE operations only (no
// system libm), the float ones rounded once, so they repeat bit for bit on any machine and give the
// correctly rounded result, which the CRT's agree with except where its own rounding differs; atan2
// within a few units of its last place (docs/deviations.md #9). MOTION's damping (0x724D90, the
// solver's 0x90D210), its rotations (0x8E7FE0), the motors' gain (0x72AC60) and the joints' angles,
// cone and orientation motor (0x916D50, 0x936E50, 0x9557D0) use them.
namespace LyN::CRuntime {

f32 libm_sse2_powf(f32 x, f32 y);
f32 libm_sse2_sinf(f32 x);
f32 libm_sse2_cosf(f32 x);

// __libm_sse2_asinf (thunk 0xAA20EA): the joints' cone (0x936E50) and orientation motor (0x9557D0)
f32 libm_sse2_asinf(f32 x);

// __libm_sse2_acosf (thunk 0xAA20C6): MTH's signed angle (0xB6BCD0), which MOTION's repulsive
// zones turn their push by (0x79D7D0)
f32 libm_sse2_acosf(f32 x);

// __libm_sse2_atan2 (thunk 0xAA229E), in double as the CRT's: the joints' angles (0x916D50)
f64 libm_sse2_atan2(f64 y, f64 x);

// _ftol2 (0xAA23D6), the float-to-integer conversion the compiler calls for a cast: FISTP to 64
// bits in the default round-to-nearest, adjusted by one toward zero, so the 64-bit truncation;
// NaN, the infinities and |x| ≥ 2^63 give FISTP's integer indefinite 0x8000000000000000. The
// callers keep EAX, the low 32 bits.
i64 ftol2(f32 x);

}  // namespace LyN::CRuntime
