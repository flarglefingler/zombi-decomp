#pragma once

#include <cstddef>

#include "Abi/Msvcr110.h"
#include "Gear/Math/Random.h"
#include "Gear/Types.h"

// The C runtime the exe imports from MSVCR110.dll, as the engine's own code:
//   libm_sse2_powf, _sinf, _cosf, _tanf, _asinf, _acosf, _atan2   the CRT's SSE2 maths, in double precision from IEEE
//                                                          operations only (spelled as the CRT's exports)
//   ftol2         the compiler's float-to-integer conversion (0xAA23D6)
//   qsort         the CRT's quicksort, which MOTION's library sorts with where the order of equal keys matters
//   Msvcr110      the gamecode's view of the runtime (Abi/Msvcr110.h): rand(), the game thread's one state
// Was: Libm.h / Libm.cpp (the maths and ftol2), Qsort.h / Qsort.cpp (qsort), msvcr110.h (Msvcr110).
// Specified in docs/deviations.md #9 and docs/formats/motion_library.md 7.

namespace LyN::CRuntime {

// The C runtime's maths the exe imports from MSVCR110 (the SSE2 entry points __libm_sse2_powf,
// _sinf, _cosf, _asinf, _acosf, _tanf and the double _atan2, called through the thunks at 0xAA20AE, 0xAA2080,
// 0xAA20CC, 0xAA20B4, 0xAA20EA, 0xAA20C6 and 0xAA229E with their arguments in XMM0 and XMM1). [I] The CRT's own code
// isn't in the exe: these are our own, computed in double precision from IEEE operations only (no
// system libm), the float ones rounded once, so they repeat bit for bit on any machine and give the
// correctly rounded result, which the CRT's agree with except where its own rounding differs; atan2
// within a few units of its last place (docs/deviations.md #9). MOTION's damping (0x724D90, the
// solver's 0x90D210), its rotations (0x8E7FE0), the motors' gain (0x72AC60) and the joints' angles,
// cone and orientation motor (0x916D50, 0x936E50, 0x9557D0) use them.
f32 libm_sse2_powf(f32 base, f32 exponent);
f32 libm_sse2_sinf(f32 angle);
f32 libm_sse2_cosf(f32 angle);

// __libm_sse2_tanf (thunk 0xAA20B4): the half field of view of the sun's cascades (0x49DA40)
f32 libm_sse2_tanf(f32 angle);

// __libm_sse2_asinf (thunk 0xAA20EA): the joints' cone (0x936E50) and orientation motor (0x9557D0)
f32 libm_sse2_asinf(f32 value);

// __libm_sse2_acosf (thunk 0xAA20C6): MTH's signed angle (0xB6BCD0), which MOTION's repulsive
// zones turn their push by (0x79D7D0)
f32 libm_sse2_acosf(f32 value);

// __libm_sse2_atan2 (thunk 0xAA229E), in double as the CRT's: the joints' angles (0x916D50)
f64 libm_sse2_atan2(f64 y, f64 x);

// _ftol2 (0xAA23D6), the float-to-integer conversion the compiler calls for a cast: FISTP to 64
// bits in the default round-to-nearest, adjusted by one toward zero, so the 64-bit truncation;
// NaN, the infinities and |x| ≥ 2^63 give FISTP's integer indefinite 0x8000000000000000. The
// callers keep EAX, the low 32 bits.
i64 ftol2(f32 value);

// The C runtime's qsort as the exe imports it (MSVCR110.dll, IAT 0xC5E464). MOTION's library sorts
// with it where the order of equal keys matters: the islands by their row count (0x8902F0 with
// 0x88F390), a mesh pair's contacts by their patch (0x909270), the narrowphase's new pair records
// (0x88CDB0). The algorithm isn't stable, so a port must repeat it exactly: a median-of-three
// quicksort with an explicit stack, partitions of at most 8 elements finished by a selection sort
// that moves the largest to the end (docs/formats/motion_library.md 7). [I] The DLL isn't among the
// game's files: this is the VS2012 CRT's published algorithm, not checked against the DLL's bytes
// (docs/deviations.md).
void qsort(void* base, size_t count, size_t width, int (*compare)(const void*, const void*));

}  // namespace LyN::CRuntime

namespace LyN::AiNative {

// The C runtime's rand() as the gamecode gets it (Abi/Msvcr110.h): the engine's one game-thread
// state, the sequence the exe's own callers draw from too.
class Msvcr110 final : public msvcr110::Interface {
public:
    i32 rand() override { return Gear::crtRand().next(); }
};

}  // namespace LyN::AiNative
