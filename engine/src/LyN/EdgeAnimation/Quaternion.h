#pragma once

#include <cmath>

#include "Gear/Core/Types.h"

// Edge's quaternions (Sony's Edge Animation runtime, which the exe carries;
// docs/formats/animation.md 1.5 and 2.1): the 48-bit "smallest three" keys, and the approximated
// slerp that the key interpolation (0xAA9B70) and the pose blend (0xC35410) share. Both run four
// channels at a time in SSE single precision; the functions here do one, with the same operations
// in the same order (the file is built with -ffp-contract=off).
namespace LyN::EdgeAnimation {

struct Quat {
    f32 x = 0, y = 0, z = 0, w = 1;
};

// The SSE estimates the runtime takes: rsqrtps (the slerp's √(1 − d), the joint matrices'
// normalisation, 0xC2E3A0) and rcpps (the slerp's 1 / sin θ, the per-joint weight rescale of
// 0xC35410). They are 12-bit approximations whose last bits differ between CPUs, so no result can
// be matched bit for bit; here they are the exact values (docs/deviations.md #8). This is the
// only place they are defined.
inline f32 rsqrtEstimate(f32 x) { return 1.0f / std::sqrt(x); }
inline f32 rcpEstimate(f32 x) { return 1.0f / x; }

// 0xAAB620 (constant rotations) and 0xAA9B70 (keys): three big-endian u16 words w0 w1 w2 hold
// three components of 15 bits each, a = w0, b = w1 >> 1, c = ((w1 & 1) << 16 | w2) >> 2, each
// times 4.315969e-05 (√2 / 32767) minus 1/√2; the fourth, the largest, is √(((1 − a²) − b²) − c²)
// (sqrtps, exact) and goes in at index w2 & 3 of (x, y, z, w).
inline Quat decode48(const u8* p) {
    const u32 w0 = u32(p[0]) << 8 | p[1], w1 = u32(p[2]) << 8 | p[3], w2 = u32(p[4]) << 8 | p[5];
    const u32 packed = w1 << 16 | w2;
    const f32 a = f32(i32(w0)) * 4.315969e-05f + -0.70710677f;
    const f32 b = f32(i32(packed >> 17)) * 4.315969e-05f + -0.70710677f;
    const f32 c = f32(i32((packed << 15) >> 17)) * 4.315969e-05f + -0.70710677f;
    const f32 largest = std::sqrt(((1.0f - a * a) - b * b) - c * c);
    f32 q[4];
    const u32 at = w2 & 3;
    const f32 rest[3] = {a, b, c};

    for (u32 i = 0, r = 0; i < 4; i++) q[i] = i == at ? largest : rest[r++];
    return {q[0], q[1], q[2], q[3]};
}

// Edge's slerp from q0 (weight 1 − u) to q1 (weight u): the shortest way (q0 takes the dot's
// sign), linear weights above d = 0.999, otherwise the angle from a four-term polynomial acos
// (Abramowitz–Stegun 4.4.46's first terms, the last in d⁴) times √(1 − d) as r − r·d with
// r = rsqrt(1 − d), and the sines from a fifth-order polynomial; not normalised.
//   0xAA9B70 (keys, 0xAAB2E4..): q0 the key before, q1 the key after;
//   0xC35410 (poses, 0xC35CF9..): q0 the left pose, q1 the right.
// Dot product ((y0·y1 + x0·x1) + z0·z1) + w0·w1; result q1·w1 + q0·(w0·s).
inline Quat slerp(const Quat& q0, const Quat& q1, f32 u) {
    const f32 dot = ((q1.y * q0.y + q1.x * q0.x) + q1.z * q0.z) + q1.w * q0.w;
    const f32 s = dot < 0.0f ? -1.0f : 1.0f;
    const f32 d = s * dot;
    f32 w0, w1;

    if (0.999f < d) {
        w0 = 1.0f - u;
        w1 = u;
    } else {
        const f32 poly = 1.5707963f - (0.2145988f - (0.08897899f - d * 0.050174303f * d) * d) * d;
        const f32 r = rsqrtEstimate(1.0f - d);
        const f32 theta = poly * (r - r * d);

        auto sine = [](f32 x) {
            const f32 x2 = x * x;
            return ((((x2 * 2.7526e-06f + -0.000198409f) * x2 + 0.008333332f) * x2 + -0.16666667f) * x2 + 1.0f) * x;
        };

        const f32 sinTheta = sine(theta);
        const f32 k0 = rcpEstimate(sinTheta);
        const f32 k = (1.0f - k0 * sinTheta) * k0 + k0;  // one Newton step

        w0 = sine(theta * (1.0f - u)) * k;
        w1 = sine(theta * u) * k;
    }

    w0 = w0 * s;
    return {q1.x * w1 + q0.x * w0, q1.y * w1 + q0.y * w0, q1.z * w1 + q0.z * w0, q1.w * w1 + q0.w * w0};
}

}  // namespace LyN::EdgeAnimation
