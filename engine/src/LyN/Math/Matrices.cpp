#include "Math/Matrices.h"

#include <cmath>
#include <algorithm>
#include <bit>

#include "Math/Float.h"

// Matrices (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   matrix.cpp                         (no class of its own)
//   matrix_interp.cpp                  (no class of its own)
//   quaternion.cpp                     (no class of its own)

namespace LyN::Math {

Gear::Mat4 invertAffine(const Gear::Mat4& a) {
    // 0x4B0A90
    const f32* m = a.m;
    f32 c00 = m[5] * m[10] - m[9] * m[6];
    f32 c10 = m[6] * m[8] - m[4] * m[10];
    f32 c20 = m[9] * m[4] - m[5] * m[8];
    const f32 det = (m[0] * c00 + m[1] * c10) + m[2] * c20;
    f32 r[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

    if (det != 0.0f) {
        const f32 inv = 1.0f / det;
        r[0] = c00 * inv;
        r[8] = c20 * inv;
        r[1] = (m[2] * m[9] - m[1] * m[10]) * inv;
        r[4] = c10 * inv;
        r[2] = (m[1] * m[6] - m[2] * m[5]) * inv;
        r[6] = (m[2] * m[4] - m[0] * m[6]) * inv;
        r[9] = (m[1] * m[8] - m[0] * m[9]) * inv;
        r[10] = (m[0] * m[5] - m[1] * m[4]) * inv;
        r[5] = (m[0] * m[10] - m[2] * m[8]) * inv;
    }

    const f32 tx = -m[12], ty = -m[13], tz = -m[14];
    r[12] = (ty * r[4] + tx * r[0]) + r[8] * tz;
    r[13] = (ty * r[5] + tx * r[1]) + r[9] * tz;
    r[14] = (ty * r[6] + tx * r[2]) + r[10] * tz;
    Gear::Mat4 o;
    for (int i = 0; i < 16; i++) o.m[i] = r[i];

    return o;
}

Gear::Mat4 mul(const Gear::Mat4& a, const Gear::Mat4& b) {
    // 0x4B0EE0
    Gear::Mat4 o;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 3; j++) {
            f32 v = (a.m[4 * i] * b.m[j] + a.m[4 * i + 1] * b.m[4 + j]) + a.m[4 * i + 2] * b.m[8 + j];
            if (i == 3) v = v + b.m[12 + j];
            o.m[4 * i + j] = v;
        }
    o.m[3] = o.m[7] = o.m[11] = 0;
    o.m[15] = 1;

    return o;
}

Gear::Mat4 mulAffine(const Gear::Mat4& a, const Gear::Mat4& b) {
    // 0xB6AD40
    Gear::Mat4 o;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            f32 v = (a.m[4 * i] * b.m[j] + a.m[4 * i + 1] * b.m[4 + j]) + a.m[4 * i + 2] * b.m[8 + j];
            if (i == 3) v = v + b.m[12 + j];
            o.m[4 * i + j] = v;
        }

    return o;
}

Gear::Mat4 rigidInverse(const Gear::Mat4& m) {
    // The 3x3 transposed (UNPCKLPS / UNPCKHPS with the table's (0, 0, 0, 1)): X' = (X.x, Y.x, Z.x,
    // 0), Y', Z'; T' = ((X'·(−T.x) + (0, 0, 0, 1)) + Y'·(−T.y)) + Z'·(−T.z) (the T row negated by
    // XORPS with the sign mask)
    Gear::Mat4 o;
    for (int j = 0; j < 3; j++) {
        o.m[4 * j + 0] = m.m[j];
        o.m[4 * j + 1] = m.m[4 + j];
        o.m[4 * j + 2] = m.m[8 + j];
        o.m[4 * j + 3] = 0.0f;
    }

    const f32 tx = -m.m[12], ty = -m.m[13], tz = -m.m[14];
    for (int j = 0; j < 4; j++) {
        const f32 e = j == 3 ? 1.0f : 0.0f;
        o.m[12 + j] = ((o.m[j] * tx + e) + o.m[4 + j] * ty) + o.m[8 + j] * tz;
    }

    return o;
}

Gear::Mat4 mulRigidInverse(const Gear::Mat4& a, const Gear::Mat4& b) {
    // Rows i < 3: (a.i.x·X' + a.i.y·Y') + a.i.z·Z'; T: ((a.T.x·X' + a.T.y·Y') + a.T.z·Z') + T'
    const Gear::Mat4 inv = rigidInverse(b);
    Gear::Mat4 o;
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            f32 v = (a.m[4 * i] * inv.m[j] + a.m[4 * i + 1] * inv.m[4 + j]) + a.m[4 * i + 2] * inv.m[8 + j];
            if (i == 3) v = v + inv.m[12 + j];
            o.m[4 * i + j] = v;
        }

    return o;
}

Gear::Mat4 rotationFromAxisAngle(const Gear::Vec3& axis, f32 angle) {
    // 0xB62C90
    const f32 h = angle * 0.5f;
    const f32 s = std::sin(h), c = std::cos(h);
    const f32 x = axis.x * s, y = axis.y * s, z = axis.z * s;
    const f32 y2 = y * 2.0f, z2 = z * 2.0f, cx2 = c * x * 2.0f, xx2 = x * x * 2.0f, zz2 = z * z2;
    Gear::Mat4 o;

    o.m[0] = 1.0f - (y * y2 + zz2);
    o.m[1] = x * y2 + c * z2;
    o.m[2] = x * z2 - c * y2;
    o.m[4] = x * y2 - c * z2;
    o.m[5] = 1.0f - (xx2 + zz2);
    o.m[6] = y * z2 + cx2;
    o.m[8] = x * z2 + c * y2;
    o.m[9] = y * z2 - cx2;
    o.m[10] = 1.0f - (xx2 + y * y2);
    o.m[3] = o.m[7] = o.m[11] = o.m[12] = o.m[13] = o.m[14] = 0.0f;
    o.m[15] = 1.0f;

    return o;
}

namespace {

// 0x498B70: (x·k, k·y, z·k), k = 1/√((x² + y²) + z²); a zero length gives zero
Gear::Vec3 normalize498(const Gear::Vec3& v) {
    const f32 len = std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z);
    if (len == 0.0f) return {0.0f, 0.0f, 0.0f};
    const f32 k = 1.0f / len;
    return {v.x * k, k * v.y, v.z * k};
}

// 0x498B10: a × b as (a.y·b.z − b.y·a.z, b.x·a.z − a.x·b.z, b.y·a.x − a.y·b.x)
Gear::Vec3 cross498(const Gear::Vec3& a, const Gear::Vec3& b) {
    return {a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
}

}  // namespace

Gear::Mat4 fromYAxis(const Gear::Vec3& axis) {
    // 0xB631A0
    const Gear::Vec3 y = normalize498(axis);
    const f32 yz = 0.0f <= y.z - y.y ? y.y : y.z;
    const f32 m = yz - y.x < 0.0f ? yz : y.x;
    Gear::Vec3 p;

    if (m == y.x)
        p = {0.0f, -y.z, y.y};
    else if (m == y.y)
        p = {-y.z, 0.0f, y.x};
    else
        p = {-y.y, y.x, 0.0f};
    const Gear::Vec3 z = normalize498(p);
    const Gear::Vec3 x = cross498(y, z);
    Gear::Mat4 r = Gear::Mat4::identity();

    r.m[0] = x.x, r.m[1] = x.y, r.m[2] = x.z, r.m[3] = 0.0f;
    r.m[4] = y.x, r.m[5] = y.y, r.m[6] = y.z, r.m[7] = 0.0f;
    r.m[8] = z.x, r.m[9] = z.y, r.m[10] = z.z, r.m[11] = 0.0f;
    r.m[12] = 0.0f, r.m[13] = 0.0f, r.m[14] = 0.0f, r.m[15] = 1.0f;

    return r;
}

void MTH_M44FromRotation(const Gear::Vec3* axis, f32 angle, Gear::Mat4* out) {
    // 0x651CB0
    if (axis && out) *out = rotationFromAxisAngle(*axis, angle);
}

void mul3x3(Gear::Mat4& out, const Gear::Mat4& a, const Gear::Mat4& b) {
    // 0x4B0D20 (a and b may be out: the result is formed first)
    f32 r[9];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r[3 * i + j] = (a.m[4 * i] * b.m[j] + a.m[4 * i + 1] * b.m[4 + j]) + a.m[4 * i + 2] * b.m[8 + j];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++) out.m[4 * i + j] = r[3 * i + j];
}

void orthonormalize(Gear::Mat4& m) {
    // 0xB6B760 (packed: each lane computed alike; the w lanes follow the same arithmetic)
    const f32 A[4] = {m.m[0], m.m[1], m.m[2], m.m[3]};
    const f32 C[4] = {m.m[8], m.m[9], m.m[10], m.m[11]};

    // t = C·A.yzx − A·C.yzx, Y' = t.yzx (Z × X)
    const f32 t[4] = {C[0] * A[1] - A[0] * C[1], C[1] * A[2] - A[1] * C[2], C[2] * A[0] - A[2] * C[0],
                      C[3] * A[3] - A[3] * C[3]};
    const f32 Y[4] = {t[1], t[2], t[0], t[3]};

    // u = A·Y'.yzx − Y'·A.yzx, Z' = u.yzx (X × Y')
    const f32 u[4] = {A[0] * Y[1] - Y[0] * A[1], A[1] * Y[2] - Y[1] * A[2], A[2] * Y[0] - Y[2] * A[0],
                      A[3] * Y[3] - Y[3] * A[3]};
    const f32 Z[4] = {u[1], u[2], u[0], u[3]};

    // The squared lengths: X's and Y''s (x + y) + z, Z''s x + (y + z)
    const f32 nX = (A[0] * A[0] + A[1] * A[1]) + A[2] * A[2];
    const f32 nY = (Y[0] * Y[0] + Y[1] * Y[1]) + Y[2] * Y[2];
    const f32 nZ = Z[0] * Z[0] + (Z[1] * Z[1] + Z[2] * Z[2]);

    auto refine = [](f32 n) {
        const f32 r = rsqrtps(n);
        return (0.5f - (r * r) * (0.5f * n)) * r + r;
    };

    const f32 sX = refine(nX), sZ = refine(nZ), sY = refine(nY);
    for (int i = 0; i < 4; i++) {
        m.m[i] = A[i] * sX;
        m.m[4 + i] = Y[i] * sY;
        m.m[8 + i] = Z[i] * sZ;
    }
}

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

    // θ = acos(|d|) (Math/Float.h; |d| isn't negative, so no π − θ), k = 1/√(1 − d²) refined, the two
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

// The scalar quaternions below were an unflagged source (the exe fuses their multiply-adds); this file is built
// with -ffp-contract=off, so the fusing is switched back on for them.
#pragma clang fp contract(on)

Quat slerp(Quat a, Quat b, f32 t) {
    f32 d = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    d = std::clamp(d, -1.0f, 1.0f);
    if (d < 0) {
        b = {-b.x, -b.y, -b.z, -b.w};
        d = -d;
    }

    f32 wa = 1 - t, wb = t;
    if (std::abs(d - 1.0f) > 1e-7f) {
        const f32 angle = std::acos(d);
        const f32 invSin = 1.0f / std::sqrt(1.0f - d * d);
        wa = std::sin((1 - t) * angle) * invSin;
        wb = std::sin(t * angle) * invSin;
    }

    Quat q{a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb, a.w * wa + b.w * wb};
    const f32 length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (length > 0) {
        q.x /= length;
        q.y /= length;
        q.z /= length;
        q.w /= length;
    }

    return q;
}

Gear::Mat4 quatMatrix(Quat q) {
    const f32 x = q.x, y = q.y, z = q.z, w = q.w;
    Gear::Mat4 m;
    m.at(0, 0) = 1 - 2 * (y * y + z * z);
    m.at(0, 1) = 2 * (x * y - z * w);
    m.at(0, 2) = 2 * (x * z + y * w);
    m.at(1, 0) = 2 * (x * y + z * w);
    m.at(1, 1) = 1 - 2 * (x * x + z * z);
    m.at(1, 2) = 2 * (y * z - x * w);
    m.at(2, 0) = 2 * (x * z - y * w);
    m.at(2, 1) = 2 * (y * z + x * w);
    m.at(2, 2) = 1 - 2 * (x * x + y * y);

    return m;
}

Quat matrixQuat(const Gear::Mat4& m) {
    const f32 x = m.at(0, 0), y = m.at(1, 1), z = m.at(2, 2);
    Quat q{};
    if (x + y + z > 0) {
        const f32 s = std::sqrt(x + y + z + 1);
        const f32 k = 0.5f / s;
        q = {(m.at(2, 1) - m.at(1, 2)) * k, (m.at(0, 2) - m.at(2, 0)) * k, (m.at(1, 0) - m.at(0, 1)) * k, s * 0.5f};
    } else if (x >= y && x >= z) {
        const f32 s = std::sqrt(x + 1 - y - z), k = 0.5f / s;
        q = {s * 0.5f, (m.at(1, 0) + m.at(0, 1)) * k, (m.at(2, 0) + m.at(0, 2)) * k, (m.at(2, 1) - m.at(1, 2)) * k};
    } else if (y >= z) {
        const f32 s = std::sqrt(1 - x + y - z), k = 0.5f / s;
        q = {(m.at(0, 1) + m.at(1, 0)) * k, s * 0.5f, (m.at(2, 1) + m.at(1, 2)) * k, (m.at(0, 2) - m.at(2, 0)) * k};
    } else {
        const f32 s = std::sqrt(1 - x - y + z), k = 0.5f / s;
        q = {(m.at(0, 2) + m.at(2, 0)) * k, (m.at(1, 2) + m.at(2, 1)) * k, s * 0.5f, (m.at(1, 0) - m.at(0, 1)) * k};
    }

    const f32 len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (len > 0) {
        q.x /= len;
        q.y /= len;
        q.z /= len;
        q.w /= len;
    }

    return q;
}

Quat eulerQuaternion(Gear::Vec3 degrees) {
    constexpr f32 halfRadians = 0.017453292f * 0.5f;
    const f32 sx = std::sin(degrees.x * halfRadians), cx = std::cos(degrees.x * halfRadians);
    const f32 sy = std::sin(degrees.y * halfRadians), cy = std::cos(degrees.y * halfRadians);
    const f32 sz = std::sin(degrees.z * halfRadians), cz = std::cos(degrees.z * halfRadians);

    return {sx * cy * cz - cx * sy * sz, cx * sy * cz + sx * cy * sz, cx * cy * sz - sx * sy * cz,
            cx * cy * cz + sx * sy * sz};
}

#pragma clang fp contract(off)

}  // namespace LyN::Math
