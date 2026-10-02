#include "mth/vec_angle.h"

#include <bit>
#include <cmath>

#include "mth/sse.h"

namespace mth {

f32 vecAngle(const core::Vec3& a, const core::Vec3& b, const core::Vec3& axis) {
    // 0xB67030. a × b through SHUFPS 0xC9: (a·b.yzx − b·a.yzx).yzx, then times the axis
    const f32 cx = a.y * b.z - b.y * a.z;
    const f32 cy = a.z * b.x - b.z * a.x;
    const f32 cz = a.x * b.y - b.x * a.y;
    const f32 tx = cx * axis.x, ty = cy * axis.y, tz = cz * axis.z;
    // The four horizontal sums, each (x + y) + z
    const f32 triple = (tx + ty) + tz;
    const f32 dot = (a.x * b.x + a.y * b.y) + a.z * b.z;
    const f32 aa = (a.x * a.x + a.y * a.y) + a.z * a.z;
    const f32 bb = (b.x * b.x + b.y * b.y) + b.z * b.z;
    const f32 n = aa * bb;
    const f32 r = rsqrtps(n);
    const f32 u = r * dot;
    f32 c = u + (0.5f - (r * r) * (0.5f * n)) * u;
    c = c < 1.0f ? c : 1.0f;    // MINPS
    c = c > -1.0f ? c : -1.0f;  // MAXPS
    const f32 x = std::fabs(c);
    const f32 p = acosPoly(x);
    const f32 s = sqrtOneMinus(x);
    const f32 pi = std::bit_cast<f32>(0x40490FDBu);
    const f32 theta = std::signbit(c) ? pi - s * p : p * s;  // PSRAD 31 picks
    // XORPS with the triple product's sign bit
    return std::bit_cast<f32>(std::bit_cast<u32>(theta) ^ (std::bit_cast<u32>(triple) & 0x80000000u));
}

}  // namespace mth
