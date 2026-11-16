#include "Math/matrix.h"

#include <cmath>

#include "Math/Sse.h"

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

}  // namespace LyN::Math
