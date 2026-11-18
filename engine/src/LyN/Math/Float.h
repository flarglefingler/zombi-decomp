#pragma once

#include <array>
#include <bit>
#include <cmath>

#include "Abi/Handles.h"
#include "Gear/Types.h"

// Float: the engine's scalar maths, in three parts.
//  - The MTH_Float* and MTH_Int* natives of the AI function table that are not vector natives: abs, min, max, blend,
//    the null test with its epsilon, cos, the random draws, and the curve getters (a curve handle is a k3d::Curve).
//  - The SSE approximations (rcpps, rsqrtps) and the vector maths' inlined arccosine and refined reciprocal square
//    root (acosPoly, sqrtOneMinus, rsqrtRefined), which the slerp, the vector angle and the motion drive share.
//  - RandomSeed, mth::RandomSeedInterface (DAT_00D91EB8): the seeded Mersenne Twister behind MTH_IntRandSeed,
//    MTH_FloatRandSeed and MTH_RandSeedSet.
// Was: float.h, float_curve.h, float_math.h, Sse.h, RandomSeed.h (sources float.cpp, float_curve.cpp, float_math.cpp,
// RandomSeed.cpp). Specified by docs/formats/motion_library.md 7 (the SSE approximations) and docs/deviations.md #10.

namespace LyN::Math {

// The MTH_Float* natives of the AI function table that aren't curves, MTH_IntAbs and MTH_IntRand
// (Abi/AiFunctionTable.h).
// 743 (0xBCDAD0): |x| (the sign bit cleared)
inline f32 MTH_FloatAbs(f32 x) { return std::fabs(x); }

// 0x6503D0: 1 when |value| <= 0.0001 (the constant at 0xC94B14), else 0
i64 MTH_FloatNullEpsilon(f32 value);

// 778 (0x651360): the larger of the two (a signed 64-bit compare)
inline i64 MTH_IntMax(i64 a, i64 b) { return a > b ? a : b; }

// 779 (0x651470): the smaller of the two (a signed 64-bit compare: b when its high half is lower, or equal and
// its low half is not above a's, else a)
inline i64 MTH_IntMin(i64 a, i64 b) { return b < a ? b : a; }

// 0x64F540: a + (b − a) × t, t clamped to 0..1
f32 MTH_FloatBlend(f32 a, f32 b, f32 t);

// 0x64FF80: b when a − b < 0, else a
f32 MTH_FloatMax(f32 a, f32 b);

// 0x6501F0: b when b − a < 0, else a
f32 MTH_FloatMin(f32 a, f32 b);

// 0x651280: the low half's absolute value, sign-extended (CDQ, XOR, SUB, CDQ: 0x80000000 stays itself)
i64 MTH_IntAbs(i64 value);

// 0x651780: the engine's shared generator stepped (DAT_00D91CC0: core::rand17), its (s >> 8) ^ s
// modulo |max − min| (IDIV, the low halves), plus min; sign-extended (CDQ). [I] max == min divides by
// zero in the exe: 0 + min here
i64 MTH_IntRand(i64 min, i64 max);

// The MTH_FloatCurve* natives of the AI function table (Abi/AiFunctionTable.h): a curve
// handle is a k3d::Curve (K3D/Curve.h). A null curve gives 0.
f32 MTH_FloatCurve(MathCurve* curve, f32 x);  // 0x64FB60 -> k3d::Curve::evaluate (0xB61450)
f32 MTH_FloatCurveMaxXGet(MathCurve* curve);  // 0x64F820: pCurve->maxx
f32 MTH_FloatCurveMaxYGet(MathCurve* curve);  // 0x64F8A0: pCurve->maxy
f32 MTH_FloatCurveMinXGet(MathCurve* curve);  // 0x64F920: pCurve->minx

// MTH's scalar natives of the AI function table (Abi/AiFunctionTable.h).
// 745, 0x64F630: cos(x) (__libm_sse2_cosf). [I] The system's cosf, which may differ from the exe's
// in the last bit.
f32 MTH_FloatCos(f32 x);

// 764, 0x650800: min + (max − min) × the engine's random table's next value (DAT_00DB9360, its
// cursor DAT_00DBB360: core::randomTable)
f32 MTH_FloatRand(f32 min, f32 max);

// The SSE approximations the exe's maths refines with a Newton step: rcpps (1/x to 12 bits) and
// rsqrtps (1/√x to 12 bits). Their results differ between CPU vendors (and models), so the
// original itself isn't bit-identical across machines (docs/formats/motion_library.md 7). [I] We
// take the exact IEEE quotient as the instruction's result, which every machine computes the
// same, then the exe's own refinement (docs/deviations.md #10).
inline f32 rcpps(f32 x) { return 1.0f / x; }

inline f32 rsqrtps(f32 x) { return 1.0f / std::sqrt(x); }

// The vector maths' arccosine as the exe inlines it, lane by lane (the slerp 0xBB8FF0, the angle
// 0xB67030, the keyframed drive 0x7267B0): for x in [0, 1], acos(x) = acosPoly(x) · sqrtOneMinus(x).
// acosPoly: P1 = ((c0·x + c1)·x + c2)·x + c3 (0xD0E110), P2 = ((d0·x + d1)·x + d2)·x + d3 (0xD0E120,
// d3 = π/2), then P1·(x·x)² + P2
inline f32 acosPoly(f32 x) {
    // The coefficients c0..c3 of P1 (0xD0E110) and d0..d3 of P2 (0xD0E120), as the IEEE bit patterns the exe stores
    const f32 c0 = std::bit_cast<f32>(0xBAA57A2Cu);
    const f32 c1 = std::bit_cast<f32>(0x3BDA90C5u);
    const f32 c2 = std::bit_cast<f32>(0xBC8BFC66u);
    const f32 c3 = std::bit_cast<f32>(0x3CFD10F8u);
    const f32 d0 = std::bit_cast<f32>(0xBD4D8392u);
    const f32 d1 = std::bit_cast<f32>(0x3DB63A9Eu);
    const f32 d2 = std::bit_cast<f32>(0xBE5BBFCAu);
    const f32 d3 = std::bit_cast<f32>(0x3FC90FDBu);  // pi / 2

    const f32 p1 = ((x * c0 + c1) * x + c2) * x + c3;
    const f32 p2 = ((x * d0 + d1) * x + d2) * x + d3;
    const f32 x2 = x * x;

    return p1 * (x2 * x2) + p2;
}

// √(1 − x): y = 1 − x, r = rsqrtps(y) (0 where y is 0: CMPEQPS, ANDNPS), u = y·r, then
// ((0.5 − u·(r·0.5))·u) + u
inline f32 sqrtOneMinus(f32 x) {
    const f32 y = 1.0f - x;
    const f32 r = y == 0.0f ? 0.0f : rsqrtps(y);
    const f32 u = y * r;

    return (0.5f - u * (r * 0.5f)) * u + u;
}

// 1/√y refined: r = rsqrtps(y), then ((0.5 − (r·r)·(0.5·y))·r) + r
inline f32 rsqrtRefined(f32 y) {
    const f32 r = rsqrtps(y);

    return (0.5f - (r * r) * (0.5f * y)) * r + r;
}

// mth::RandomSeedInterface (DAT_00D91EB8, made with the engine's other interfaces by 0x607F40 and
// handed to the gamecode under that name; vtable 0xD0FE0C, constructor 0xB928A0): a Mersenne
// Twister of 624 words whose tempering shifts right arithmetically (SAR 11 and 18, where the
// reference algorithm shifts logically). MTH_IntRandSeed, MTH_FloatRandSeed and MTH_RandSeedSet
// are the AI natives over it; the horde's spawn points (rabbids::AI_Horde,
// docs/gameplay/zombies.md 3.4) draw from it. The AI director's start (0x1029F3C0, the AI manager's
// init) reseeds it with MTH_IntRand(0, 100000) through MTH_RandSeedSet
// (Rabbids/Bunnies/Horde/AI_Horde.h).
class RandomSeed {
public:
    // 0xB928A0: seeded with 1 (0xB92C10), then a first generation (0xB92A20)
    RandomSeed();

    // 0xB92C10: state[0] = s, then state[i] = (state[i − 1] ^ state[i − 1] >> 30) × 0x6C078965 + i;
    // the index 0
    void seed(u32 seedValue);

    // 0xB92990: a new generation when the index is 0 (so the first value comes from a second
    // generation); the word at the index tempered (y ^= y >> 11 arithmetic, y ^= (y << 7) &
    // 0x9D2C5680, y ^= (y << 15) & 0xEFC60000, y ^= y >> 18 arithmetic); the index on, modulo 624
    u32 next();

    // vt+0x2C (0xB92B70): next() modulo (max − min) as unsigned, plus min (max − min of 0 divides
    // by zero in the exe; no caller passes it)
    i32 range(i32 min, i32 max);

    // vt+0x30 (0xB92B30): the seeded float range uses 0xB92940's
    // single-precision conversion of the next word, scaled twice.
    f32 floatRange(f32 min, f32 max);

private:
    // 0xB92A20: every word from its own top bit and its successor's low 31 bits, shifted right by
    // one, XOR the word 397 on (and 0x9908B0DF when the sum is odd)
    void generate();

    // The twister's state length: 624 words (0xB92A20, 0xB92C10)
    static constexpr u32 kStateSize = 624;

    u32 index_ = 0;                        // +4
    std::array<u32, kStateSize> state_{};  // +8
};

// DAT_00D91EB8
RandomSeed& randomSeed();

// 782, 0x651750: the generator's vt+0x2C with the low words of the AI's 64-bit min and max
i64 MTH_IntRandSeed(i64 min, i64 max);

// 805, 0x652630: the generator's vt+0x10 (0xB92C10, seed()) with the AI's 64-bit argument's low word
void MTH_RandSeedSet(i64 seed);

}  // namespace LyN::Math
