#pragma once

#include <cmath>

#include "core/math.h"

// The DLL's matrix and quaternion helpers the torch's placement uses, with the DLL's single-
// precision operation order (the files that use them are built with -ffp-contract=off). A matrix
// is the engine's transform block as core::Mat4 holds it: m[0..2] the X axis, m[4..6] Y, m[8..10] Z,
// m[12..14] the translation.
namespace rabbids {

// Turns the matrix's axes about its own axis by `angle` (thiscall on the matrix; cosf, sinf).
// 0x10024BE0, about Z: X' = Y s + X c, Y' = Y c - X s.
inline void rotateLocalZ(core::Mat4& m, f32 angle) {
    const f32 c = std::cos(angle), s = std::sin(angle);
    for (int k = 0; k < 3; k++) {
        const f32 x = m.m[k], y = m.m[4 + k];
        m.m[k] = y * s + x * c;
        m.m[4 + k] = y * c - x * s;
    }
}
// 0x10024A40, about X: Y' = Z s + Y c, Z' = Z c - Y s.
inline void rotateLocalX(core::Mat4& m, f32 angle) {
    const f32 c = std::cos(angle), s = std::sin(angle);
    for (int k = 0; k < 3; k++) {
        const f32 y = m.m[4 + k], z = m.m[8 + k];
        m.m[4 + k] = z * s + y * c;
        m.m[8 + k] = z * c - y * s;
    }
}
// 0x10024B10, about Y: X' = X c - Z s, Z' = Z c + X s.
inline void rotateLocalY(core::Mat4& m, f32 angle) {
    const f32 c = std::cos(angle), s = std::sin(angle);
    for (int k = 0; k < 3; k++) {
        const f32 x = m.m[k], z = m.m[8 + k];
        m.m[k] = x * c - z * s;
        m.m[8 + k] = z * c + x * s;
    }
}

// 0x102FF6F0: the rows X, Y, Z of a frame from a sight and a banking: Y and Z normalised (zero when
// null), X = Y × Z (Z.y + 1 first when that's within 1e-7 of zero) normalised, then Z = X × Y
// (the interactive callbacks' initial frame, a commode's door frame)
inline void frameRows(core::Vec3 sight, core::Vec3 banking, core::Vec3 rows[3]) {
    auto unit = [](core::Vec3 v) {
        const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (l == 0.0f) return core::Vec3{};
        const f32 inv = 1.0f / l;
        return core::Vec3{v.x * inv, v.y * inv, v.z * inv};
    };
    core::Vec3 y = unit(sight), z = unit(banking);
    core::Vec3 x{y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    if (std::fabs(x.x) <= 1e-07f && std::fabs(x.y) <= 1e-07f && std::fabs(x.z) <= 1e-07f) {
        z.y = z.y + 1.0f;
        x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    }
    const f32 l = std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
    if (l == 0.0f) {
        x = {};
    } else {
        const f32 inv = 1.0f / l;
        x = {inv * x.x, inv * x.y, inv * x.z};
    }
    z = {y.z * x.y - y.y * x.z, y.x * x.z - y.z * x.x, y.y * x.x - y.x * x.y};
    rows[0] = x;
    rows[1] = y;
    rows[2] = z;
}

struct Quat {
    f32 x = 0, y = 0, z = 0, w = 1;
};

// 0x10301A50: the rotation of a matrix as a unit quaternion.
inline Quat quatFromMatrix(const core::Mat4& matrix) {
    const f32* m = matrix.m;
    const f32 m00 = m[0], m11 = m[5], m22 = m[10];
    const f32 trace = m00 + m11 + m22;
    Quat q;
    if (trace > 0.0f) {
        const f32 s = std::sqrt(trace + 1.0f), f = 0.5f / s;
        q.w = s * 0.5f;
        q.x = (m[6] - m[9]) * f;
        q.y = (m[8] - m[2]) * f;
        q.z = (m[1] - m[4]) * f;
    } else {
        const int largest = m00 < m11 ? (m11 < m22 ? 3 : 2) : (m00 < m22 ? 3 : 1);
        if (largest == 1) {
            const f32 s = std::sqrt(m00 + 1.0f - m11 - m22), f = 0.5f / s;
            q.x = s * 0.5f;
            q.y = (m[4] + m[1]) * f;
            q.z = (m[8] + m[2]) * f;
            q.w = (m[6] - m[9]) * f;
        } else if (largest == 2) {
            const f32 s = std::sqrt(1.0f - m00 + m11 - m22), f = 0.5f / s;
            q.y = s * 0.5f;
            q.z = (m[9] + m[6]) * f;
            q.x = (m[4] + m[1]) * f;
            q.w = (m[8] - m[2]) * f;
        } else {
            const f32 s = std::sqrt(1.0f - m00 - m11 + m22), f = 0.5f / s;
            q.z = s * 0.5f;
            q.x = (m[8] + m[2]) * f;
            q.y = (m[9] + m[6]) * f;
            q.w = (m[1] - m[4]) * f;
        }
    }
    const f32 inv = 1.0f / std::sqrt(q.y * q.y + q.x * q.x + q.z * q.z + q.w * q.w);
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

// 0x10301CE0: from `a` toward `b` by t, the shortest way (b negated when the dot product is
// negative). Within 1e-7 of the same rotation, or at an angle of exactly 0, it's `a` unchanged.
inline Quat quatSlerp(const Quat& a, const Quat& b, f32 t) {
    f32 dot = b.x * a.x + b.y * a.y + b.z * a.z + b.w * a.w;
    Quat to = b;
    if (dot > 1.0f) {
        dot = 1.0f;
    } else if (dot < -1.0f || dot < 0.0f) {
        dot = dot < -1.0f ? 1.0f : -dot;
        to = {b.x * -1.0f, b.y * -1.0f, b.z * -1.0f, b.w * -1.0f};
    }
    if (!(std::fabs(dot - 1.0f) > 1e-7f)) return a;
    const f32 theta = std::acos(dot);
    const f32 invSin = 1.0f / std::sqrt(1.0f - dot * dot);
    if (theta == 0.0f) return a;
    const f32 s0 = std::sin((1.0f - t) * theta) * invSin;
    const f32 s1 = std::sin(theta * t) * invSin;
    const Quat r{s1 * to.x + a.x * s0, s1 * to.y + a.y * s0, s1 * to.z + a.z * s0, s1 * to.w + a.w * s0};
    const f32 inv = 1.0f / std::sqrt(r.y * r.y + r.x * r.x + r.z * r.z + r.w * r.w);
    return {r.x * inv, r.y * inv, r.z * inv, r.w * inv};
}

// 0x10301F40: the rotation matrix of a unit quaternion, with no translation.
inline core::Mat4 matrixFromQuat(const Quat& q) {
    const f32 x2 = q.x * 2.0f;
    const f32 a = 0.5f - x2 * q.x;
    const f32 xy2 = q.y * x2, xz2 = q.z * x2, xw2 = q.w * x2;
    const f32 y2 = q.y * 2.0f;
    const f32 yz2 = y2 * q.z, yy2 = y2 * q.y, yw2 = y2 * q.w;
    const f32 z2 = q.z * 2.0f;
    const f32 b = 0.5f - yy2;
    const f32 zz2 = z2 * q.z, zw2 = z2 * q.w;
    const f32 c = 0.5f - zz2;
    core::Mat4 m;
    m.m[0] = c + b;
    m.m[1] = zw2 + xy2;
    m.m[2] = xz2 - yw2;
    m.m[3] = 0;
    m.m[4] = xy2 - zw2;
    m.m[5] = c + a;
    m.m[6] = yz2 + xw2;
    m.m[7] = 0;
    m.m[8] = yw2 + xz2;
    m.m[9] = yz2 - xw2;
    m.m[10] = b + a;
    m.m[11] = 0;
    m.m[12] = m.m[13] = m.m[14] = 0;
    m.m[15] = 1;
    return m;
}

// 0x102FEFB0 -> 0x10301CA0: the rotation from `from` toward `to` by t, through their quaternions
// (so even t = 1 gives `to`'s rotation rebuilt from its quaternion); no translation.
inline core::Mat4 matrixSlerp(const core::Mat4& from, const core::Mat4& to, f32 t) {
    return matrixFromQuat(quatSlerp(quatFromMatrix(from), quatFromMatrix(to), t));
}

// 0x1005F560 (thiscall: the matrix's inverse into this one): the rotation's adjugate over its
// determinant (identity when the determinant is 0), the translation -t through it; the w column
// (0, 0, 0, 1).
inline core::Mat4 matrixInverse(const core::Mat4& matrix) {
    const f32* s = matrix.m;
    f32 i00, i01, i02, i10, i11, i12, i20, i21, i22;
    const f32 s4 = s[4];
    i10 = s[6] * s[8] - s4 * s[10];
    i00 = s[5] * s[10] - s[9] * s[6];
    const f32 s2 = s[2];
    i20 = s[9] * s4 - s[5] * s[8];
    const f32 det = s[0] * i00 + s[1] * i10 + s2 * i20;
    if (det == 0.0f) {
        i00 = 1, i01 = 0, i02 = 0, i10 = 0, i11 = 1, i12 = 0, i20 = 0, i21 = 0, i22 = 1;
    } else {
        const f32 inv = 1.0f / det;
        const f32 s1 = s[1];
        i00 = i00 * inv;
        i20 = i20 * inv;
        i01 = (s2 * s[9] - s1 * s[10]) * inv;
        i10 = i10 * inv;
        i02 = (s1 * s[6] - s2 * s[5]) * inv;
        i12 = (s2 * s[4] - s[0] * s[6]) * inv;
        i21 = (s1 * s[8] - s[0] * s[9]) * inv;
        i22 = (s[0] * s[5] - s[1] * s4) * inv;
        i11 = (s[0] * s[10] - s2 * s[8]) * inv;
    }
    const f32 ty = -s[13], tx = -s[12], tz = -s[14];
    core::Mat4 m;
    m.m[0] = i00, m.m[1] = i01, m.m[2] = i02, m.m[3] = 0;
    m.m[4] = i10, m.m[5] = i11, m.m[6] = i12, m.m[7] = 0;
    m.m[8] = i20, m.m[9] = i21, m.m[10] = i22, m.m[11] = 0;
    m.m[12] = ty * i10 + tx * i00 + i20 * tz;
    m.m[13] = ty * i11 + tx * i01 + i21 * tz;
    m.m[14] = ty * i12 + tx * i02 + i22 * tz;
    m.m[15] = 1;
    return m;
}

// 0x10012790 (thiscall: a × b into this one): `a` then `b` (rows through b's rotation, a's
// translation through b's matrix); the w column (0, 0, 0, 1).
inline core::Mat4 matrixMul(const core::Mat4& matrixA, const core::Mat4& matrixB) {
    const f32* a = matrixA.m;
    const f32* b = matrixB.m;
    core::Mat4 m;
    m.m[13] = a[12] * b[1] + a[13] * b[5] + b[9] * a[14] + b[13];
    m.m[14] = b[2] * a[12] + b[6] * a[13] + a[14] * b[10] + b[14];
    m.m[12] = a[12] * b[0] + b[4] * a[13] + a[14] * b[8] + b[12];
    m.m[5] = a[4] * b[1] + a[5] * b[5] + a[6] * b[9];
    m.m[8] = a[8] * b[0] + a[9] * b[4] + a[10] * b[8];
    m.m[1] = a[0] * b[1] + a[1] * b[5] + a[2] * b[9];
    m.m[2] = a[0] * b[2] + a[1] * b[6] + a[2] * b[10];
    m.m[4] = a[4] * b[0] + a[5] * b[4] + a[6] * b[8];
    m.m[0] = a[0] * b[0] + a[1] * b[4] + a[2] * b[8];
    m.m[6] = a[4] * b[2] + a[5] * b[6] + a[6] * b[10];
    m.m[9] = a[8] * b[1] + a[9] * b[5] + a[10] * b[9];
    m.m[10] = a[8] * b[2] + a[9] * b[6] + a[10] * b[10];
    m.m[3] = m.m[7] = m.m[11] = 0;
    m.m[15] = 1;
    return m;
}

}  // namespace rabbids
