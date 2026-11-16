#include "Math/matrix_interp.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Math/Sse.h"

namespace LyN::Math {

namespace {

// The rsqrtps estimate, exact (docs/deviations.md #8)
f32 rsqrt(f32 x) { return 1.0f / std::sqrt(x); }

}  // namespace

Quat4 matrixToQuat(const Gear::Mat4& M) {
    // 0xBB8780: m_rc = M[r][c] (row r's lane c); m13 is the Y row's w lane
    auto m = [&](int r, int c) { return M.m[4 * r + c]; };
    const f32 trace = (m(0, 0) + m(1, 1)) + m(2, 2);
    const bool pos = 0.0f < trace;
    const bool A = m(1, 1) < m(0, 0) && m(2, 2) < m(0, 0);
    const bool B = m(2, 2) < m(1, 1);

    // The signs flipped on the diagonal's lanes (only when the trace isn't positive)
    f32 S[4] = {1, 1, 1, 1};
    if (!pos) {
        if (A) {
            S[1] = S[2] = -1;
        } else if (B) {
            S[0] = S[2] = -1;
        } else {
            S[0] = S[1] = -1;
        }
    }

    const f32 v[4] = {m(0, 0) * S[0], m(1, 1) * S[1], m(2, 2) * S[2], 1.0f * S[3]};
    const f32 s6[4] = {v[0] + v[2], v[1] + v[3], v[2] + v[0], v[3] + v[1]};
    const f32 rad = s6[0] + s6[1];  // (every lane the same: 4 × the largest component squared)
    const f32 e[4] = {m(2, 1) * S[0], m(0, 2) * S[1], m(1, 0) * S[2], m(1, 3) * S[3]};
    const f32 k[4] = {m(1, 2) - e[0], m(2, 0) - e[1], m(0, 1) - e[2], rad - e[3]};
    f32 sel[4];

    if (pos) {
        sel[0] = k[0], sel[1] = k[1], sel[2] = k[2], sel[3] = k[3];
    } else if (A) {
        sel[0] = k[3], sel[1] = k[2], sel[2] = k[1], sel[3] = k[0];
    } else if (B) {
        sel[0] = k[2], sel[1] = k[3], sel[2] = k[0], sel[3] = k[1];
    } else {
        sel[0] = k[1], sel[1] = k[0], sel[2] = k[3], sel[3] = k[2];
    }

    const f32 r = rsqrt(rad);
    f32 q[4];
    for (int i = 0; i < 4; i++) {
        const f32 h = sel[i] * 0.5f;
        const f32 u = r * h;
        q[i] = u + (0.5f - (r * r) * (0.5f * rad)) * u;
    }

    return {q[0], q[1], q[2], q[3]};
}

Quat4 slerp(Quat4 a, const Quat4& b, f32 t) {
    // 0xBB8FF0: d = (ax·bx + az·bz) + (ay·by + aw·bw) (MULPS, SHUFPS 0x4E, ADDPS, SHUFPS 0x11, ADDPS)
    const f32 d = (a.x * b.x + a.z * b.z) + (a.y * b.y + a.w * b.w);
    if (d <= 0.0f) a = {-a.x, -a.y, -a.z, -a.w};
    const f32 ad = std::fabs(d);
    if (ad > 0.998f) {  // the lanes' thresholds (0.995, 0.995, 0.998, 0.995, 0xD173F0) all passed
        return {(b.x - a.x) * t + a.x, (b.y - a.y) * t + a.y, (b.z - a.z) * t + a.z, (b.w - a.w) * t + a.w};
    }

    // θ = acos(|d|) (Math/Sse.h; |d| isn't negative, so no π − θ), k = 1/√(1 − d²) refined, the two
    // angles (1 − t)·θ and t·θ (UNPCKLPS), each one's sine by the polynomial on min(|α|, π − |α|)
    // with α's sign (0xD0E0C0, 0xD0E0D0)
    const f32 theta = acosPoly(ad) * sqrtOneMinus(ad);
    const f32 k = rsqrtRefined(1.0f - ad * ad);
    auto sine = [](f32 alpha) {
        const f32 pi = std::bit_cast<f32>(0x40490FDBu);
        const f32 e0 = std::bit_cast<f32>(0xB2CD4CA8u), e1 = std::bit_cast<f32>(0x3638B94Fu),
                  e2 = std::bit_cast<f32>(0xB9500C03u), e3 = std::bit_cast<f32>(0x3C088887u),
                  f0 = std::bit_cast<f32>(0xBE2AAAABu);
        const f32 abs = std::fabs(alpha);
        const f32 other = pi - abs;
        const f32 m = abs < other ? abs : other;  // MINPS
        const f32 m2 = m * m;
        const f32 poly = ((((m2 * e0 + e1) * m2 + e2) * m2 + e3) * m2 + f0) * m2 + 1.0f;

        return poly * std::copysign(m, alpha);  // ORPS with α's sign
    };

    const f32 w0 = sine((1.0f - t) * theta) * k, w1 = sine(t * theta) * k;
    return {a.x * w0 + b.x * w1, a.y * w0 + b.y * w1, a.z * w0 + b.z * w1, a.w * w0 + b.w * w1};
}

Gear::Mat4 matrixInterp(const Gear::Mat4& A, const Gear::Mat4& B, f32 t) {
    // 0xBB8290
    const Quat4 q = slerp(matrixToQuat(A), matrixToQuat(B), t);
    f32 T[4];
    for (int i = 0; i < 4; i++) T[i] = t * (B.m[12 + i] - A.m[12 + i]) + A.m[12 + i];
    const f32 x = q.x, y = q.y, z = q.z, w = q.w;
    const f32 x2 = x + x, y2 = y + y, z2 = z + z;
    Gear::Mat4 o;
    const f32 rows[12] = {(1.0f - z * z2) - y * y2, x * y2 + z2 * w,          z * x2 - y2 * w,          0.0f,
                          x * y2 - z2 * w,          (1.0f - x * x2) - z * z2, y * z2 + x2 * w,          0.0f,
                          z * x2 + y2 * w,          y * z2 - x2 * w,          (1.0f - y * y2) - x * x2, 0.0f};

    for (int i = 0; i < 12; i++) o.m[i] = rows[i];
    for (int i = 0; i < 4; i++) o.m[12 + i] = T[i];
    return o;
}

}  // namespace LyN::Math
