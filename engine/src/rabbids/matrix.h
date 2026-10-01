#pragma once

#include <cmath>

#include "core/math.h"

// The DLL's matrix and quaternion helpers (the torch's placement, the finishing blow's), with the DLL's single-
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

// 0x10012790 (thiscall, out may be a): a then b, the rows through b's (out row i = a's row i times
// b's 3×3, its translation a's through b's plus b's), out's fourth column (0, 0, 0, 1).
inline core::Mat4 matrixMul(const core::Mat4& A, const core::Mat4& B) {
    const f32* a = A.m;
    const f32* b = B.m;
    core::Mat4 r;
    f32* o = r.m;
    o[13] = a[12] * b[1] + a[13] * b[5] + b[9] * a[14] + b[13];
    o[14] = b[2] * a[12] + b[6] * a[13] + a[14] * b[10] + b[14];
    o[12] = a[12] * b[0] + b[4] * a[13] + a[14] * b[8] + b[12];
    o[5] = a[4] * b[1] + a[5] * b[5] + a[6] * b[9];
    o[8] = a[8] * b[0] + a[9] * b[4] + a[10] * b[8];
    o[1] = a[0] * b[1] + a[1] * b[5] + a[2] * b[9];
    o[2] = a[0] * b[2] + a[1] * b[6] + a[2] * b[10];
    o[4] = a[4] * b[0] + a[5] * b[4] + a[6] * b[8];
    o[0] = a[0] * b[0] + a[1] * b[4] + a[2] * b[8];
    o[6] = a[4] * b[2] + a[5] * b[6] + a[6] * b[10];
    o[9] = a[8] * b[1] + a[9] * b[5] + a[10] * b[9];
    o[10] = a[8] * b[2] + a[9] * b[6] + a[10] * b[10];
    o[11] = o[7] = o[3] = 0.0f;
    o[15] = 1.0f;
    return r;
}

// 0x100246B0: the inverse of a rigid frame, its 3×3 transposed and the translation taken back
// through it
inline core::Mat4 matrixRigidInverse(const core::Mat4& M) {
    const f32* m = M.m;
    core::Mat4 r;
    f32* o = r.m;
    o[0] = m[0];
    o[5] = m[5];
    o[10] = m[10];
    o[1] = m[4];
    o[2] = m[8];
    o[4] = m[1];
    o[6] = m[9];
    o[8] = m[2];
    o[9] = m[6];
    const f32 tx = -m[12], ty = -m[13], tz = -m[14];
    o[11] = o[7] = o[3] = 0.0f;
    o[15] = 1.0f;
    o[12] = o[0] * tx + ty * m[1] + m[2] * tz;
    o[13] = o[1] * tx + ty * o[5] + m[6] * tz;
    o[14] = o[6] * ty + tx * o[2] + o[10] * tz;
    return r;
}

// 0x1005F560 (thiscall: into `this`): the inverse of an affine frame, its 3×3 by cofactors over the
// determinant (with a determinant of exactly 0, the identity's), the translation taken back
// through it
inline core::Mat4 matrixInverse(const core::Mat4& M) {
    const f32* m = M.m;
    const f32 m4 = m[4];
    f32 c10 = m[6] * m[8] - m4 * m[10];
    f32 c00 = m[5] * m[10] - m[9] * m[6];
    f32 c20 = m[9] * m4 - m[5] * m[8];
    const f32 det = m[0] * c00 + m[1] * c10 + m[2] * c20;
    f32 c01, c02, c11, c12, c21, c22;
    if (det == 0.0f) {
        c11 = 1.0f;
        c00 = 1.0f;
        c20 = 0.0f;
        c12 = 0.0f;
        c10 = 0.0f;
        c02 = 0.0f;
        c01 = 0.0f;
        c21 = 0.0f;
        c22 = 1.0f;
    } else {
        const f32 f = 1.0f / det;
        c00 = c00 * f;
        c20 = c20 * f;
        c01 = (m[2] * m[9] - m[1] * m[10]) * f;
        c10 = c10 * f;
        c02 = (m[1] * m[6] - m[2] * m[5]) * f;
        c12 = (m[2] * m4 - m[0] * m[6]) * f;
        c21 = (m[1] * m[8] - m[0] * m[9]) * f;
        c22 = (m[0] * m[5] - m[1] * m4) * f;
        c11 = (m[0] * m[10] - m[2] * m[8]) * f;
    }
    const f32 ty = -m[13], tx = -m[12], tz = -m[14];
    core::Mat4 r;
    f32* o = r.m;
    o[12] = ty * c10 + tx * c00 + c20 * tz;
    o[13] = ty * c11 + tx * c01 + c21 * tz;
    o[14] = ty * c12 + tx * c02 + c22 * tz;
    o[0] = c00;
    o[1] = c01;
    o[2] = c02;
    o[4] = c10;
    o[5] = c11;
    o[6] = c12;
    o[8] = c20;
    o[9] = c21;
    o[10] = c22;
    o[11] = o[7] = o[3] = 0.0f;
    o[15] = 1.0f;
    return r;
}

// 0x102FF480: the rotation by `angle` about the unit `axis` (its quaternion's matrix: sinf, cosf of
// the half angle), no translation
inline core::Mat4 matrixRotation(core::Vec3 axis, f32 angle) {
    const f32 half = angle * 0.5f;
    const f32 s = std::sin(half);
    const f32 X = axis.x * s, Y = axis.y * s, Z = axis.z * s;
    const f32 c = std::cos(half);
    const f32 Z2 = Z * 2.0f, X2 = X * 2.0f, Y2 = Y * 2.0f;
    const f32 X2c = X2 * c, X2X = X2 * X, Y2c = Y2 * c, Z2c = Z2 * c, Y2Y = Y2 * Y;
    const f32 Z2Y = Z2 * Y, Z2Z = Z2 * Z, Y2X = Y2 * X, Z2X = Z2 * X;
    core::Mat4 r;
    f32* o = r.m;
    o[11] = o[7] = o[3] = 0.0f;
    o[15] = 1.0f;
    o[0] = 1.0f - (Z2Z + Y2Y);
    o[1] = Y2X + Z2c;
    o[4] = Y2X - Z2c;
    o[2] = Z2X - Y2c;
    o[8] = Z2X + Y2c;
    o[5] = 1.0f - (Z2Z + X2X);
    o[6] = Z2Y + X2c;
    o[9] = Z2Y - X2c;
    o[10] = 1.0f - (Y2Y + X2X);
    o[14] = o[13] = o[12] = 0.0f;
    return r;
}

// 0x102FF610: the rotation by `angle` about the unit `axis` through the point `p` (0x102FF480's,
// its translation p − p·R)
inline core::Mat4 matrixRotationAbout(core::Vec3 p, core::Vec3 axis, f32 angle) {
    core::Mat4 r = matrixRotation(axis, angle);
    f32* o = r.m;
    o[12] = ((p.x - o[0] * p.x) - o[4] * p.y) - o[8] * p.z;
    o[13] = ((p.y - o[1] * p.x) - o[5] * p.y) - o[9] * p.z;
    o[11] = o[7] = o[3] = 0.0f;
    o[15] = 1.0f;
    o[14] = ((p.z - o[2] * p.x) - o[6] * p.y) - o[10] * p.z;
    return r;
}

}  // namespace rabbids
