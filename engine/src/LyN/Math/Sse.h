#pragma once

#include <bit>
#include <cmath>

#include "Gear/Core/Types.h"

// The SSE approximations the exe's maths refines with a Newton step: rcpps (1/x to 12 bits) and
// rsqrtps (1/√x to 12 bits). Their results differ between CPU vendors (and models), so the
// original itself isn't bit-identical across machines (docs/formats/motion_library.md 7). [I] We
// take the exact IEEE quotient as the instruction's result, which every machine computes the
// same, then the exe's own refinement (docs/deviations.md #10).
namespace LyN::Math {

inline f32 rcpps(f32 x) { return 1.0f / x; }
inline f32 rsqrtps(f32 x) { return 1.0f / std::sqrt(x); }

// The vector maths' arccosine as the exe inlines it, lane by lane (the slerp 0xBB8FF0, the angle
// 0xB67030, the keyframed drive 0x7267B0): for x in [0, 1], acos(x) = acosPoly(x) · sqrtOneMinus(x).
// acosPoly: P1 = ((c0·x + c1)·x + c2)·x + c3 (0xD0E110), P2 = ((d0·x + d1)·x + d2)·x + d3 (0xD0E120,
// d3 = π/2), then P1·(x·x)² + P2
inline f32 acosPoly(f32 x) {
    const f32 c0 = std::bit_cast<f32>(0xBAA57A2Cu), c1 = std::bit_cast<f32>(0x3BDA90C5u),
              c2 = std::bit_cast<f32>(0xBC8BFC66u), c3 = std::bit_cast<f32>(0x3CFD10F8u);
    const f32 d0 = std::bit_cast<f32>(0xBD4D8392u), d1 = std::bit_cast<f32>(0x3DB63A9Eu),
              d2 = std::bit_cast<f32>(0xBE5BBFCAu), d3 = std::bit_cast<f32>(0x3FC90FDBu);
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

}  // namespace LyN::Math
