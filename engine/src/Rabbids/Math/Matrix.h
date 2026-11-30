#pragma once

#include <cmath>

#include "Gear/Math/Math.h"

// The DLL's matrix and quaternion helpers (the torch's placement, the finishing blow's), with the DLL's single-
// precision operation order (the files that use them are built with -ffp-contract=off). A matrix
// is the engine's transform block as core::Mat4 holds it: m[0..2] the X axis, m[4..6] Y, m[8..10] Z,
// m[12..14] the translation.
//
// Free inline functions: the local rotations of a matrix (X, Y, Z), the frames built from directions, the quaternion
// of a matrix and back with its slerp, the products and inverses of the DLL's rows, a rotation about an axis or a
// point, and the angles of a direction or of a matrix. Each unit that includes them is built with its own copy and
// the linker keeps one, so every expression keeps the DLL's operation order: nothing here is regrouped or fused.
namespace Rabbids {

// Turns the matrix's axes about its own axis by `angle` (thiscall on the matrix; cosf, sinf).
// 0x10024BE0, about Z: X' = Y s + X c, Y' = Y c - X s.
inline void rotateLocalZ(Gear::Mat4& m, f32 angle) {
    const f32 c = std::cos(angle);
    const f32 s = std::sin(angle);

    for (int k = 0; k < 3; k++) {
        const f32 x = m.m[k];
        const f32 y = m.m[4 + k];

        m.m[k] = y * s + x * c;
        m.m[4 + k] = y * c - x * s;
    }
}

// 0x10024A40, about X: Y' = Z s + Y c, Z' = Z c - Y s.
inline void rotateLocalX(Gear::Mat4& m, f32 angle) {
    const f32 c = std::cos(angle);
    const f32 s = std::sin(angle);

    for (int k = 0; k < 3; k++) {
        const f32 y = m.m[4 + k];
        const f32 z = m.m[8 + k];

        m.m[4 + k] = z * s + y * c;
        m.m[8 + k] = z * c - y * s;
    }
}

// 0x10195BE0, about the world's Z (each axis's x and y turned; the translation kept): x' = x c - y s,
// y' = y c + x s.
inline void rotateWorldZ(Gear::Mat4& m, f32 angle) {
    const f32 c = std::cos(angle);
    const f32 s = std::sin(angle);

    for (int k = 0; k < 3; k++) {
        const f32 x = m.m[4 * k];
        const f32 y = m.m[4 * k + 1];

        m.m[4 * k] = x * c - y * s;
        m.m[4 * k + 1] = y * c + x * s;
    }
}

// 0x10024B10, about Y: X' = X c - Z s, Z' = Z c + X s.
inline void rotateLocalY(Gear::Mat4& m, f32 angle) {
    const f32 c = std::cos(angle);
    const f32 s = std::sin(angle);

    for (int k = 0; k < 3; k++) {
        const f32 x = m.m[k];
        const f32 z = m.m[8 + k];

        m.m[k] = x * c - z * s;
        m.m[8 + k] = z * c + x * s;
    }
}

// 0x102FF6F0: the rows X, Y, Z of a frame from a sight and a banking: Y and Z normalised (zero when
// null), X = Y × Z (Z.y + 1 first when that's within 1e-7 of zero) normalised, then Z = X × Y
// (the interactive callbacks' initial frame, a commode's door frame)
inline void frameRows(Gear::Vec3 sight, Gear::Vec3 banking, Gear::Vec3 rows[3]) {
    auto unit = [](Gear::Vec3 vector) {
        const f32 length = std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
        if (length == 0.0f) return Gear::Vec3{};

        const f32 inverseLength = 1.0f / length;
        return Gear::Vec3{vector.x * inverseLength, vector.y * inverseLength, vector.z * inverseLength};
    };

    Gear::Vec3 y = unit(sight);
    Gear::Vec3 z = unit(banking);
    Gear::Vec3 x{y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};

    if (std::fabs(x.x) <= 1e-07f && std::fabs(x.y) <= 1e-07f && std::fabs(x.z) <= 1e-07f) {
        z.y = z.y + 1.0f;
        x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    }

    const f32 xLength = std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
    if (xLength == 0.0f) {
        x = {};
    } else {
        const f32 inverseLength = 1.0f / xLength;
        x = {inverseLength * x.x, inverseLength * x.y, inverseLength * x.z};
    }

    z = {y.z * x.y - y.y * x.z, y.x * x.z - y.z * x.x, y.y * x.x - y.x * x.y};
    rows[0] = x;
    rows[1] = y;
    rows[2] = z;
}

// 0x102FF9F0: the rows X, Y, Z of a frame from a direction (its Z) and a second one (its Y, made
// orthogonal): Y the second normalised, Z the first normalised (each zero when null), X = Y × Z
// (Y.x + 1 first when that's within 1e-7 of zero) normalised, then Y = Z × X
inline void frameZY(Gear::Vec3 z0, Gear::Vec3 y0, Gear::Vec3 rows[3]) {
    auto unit = [](Gear::Vec3 vector) {
        const f32 length = std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
        if (length == 0.0f) return Gear::Vec3{};

        const f32 inverseLength = 1.0f / length;
        return Gear::Vec3{vector.x * inverseLength, vector.y * inverseLength, vector.z * inverseLength};
    };

    Gear::Vec3 y = unit(y0);
    Gear::Vec3 z = unit(z0);
    Gear::Vec3 x{y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};

    if (std::fabs(x.x) <= 1e-07f && std::fabs(x.y) <= 1e-07f && std::fabs(x.z) <= 1e-07f) {
        y.x = y.x + 1.0f;
        x = {y.y * z.z - z.y * y.z, z.x * y.z - y.x * z.z, z.y * y.x - y.y * z.x};
    }

    const f32 xLength = std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z);
    if (xLength == 0.0f) {
        x = {};
    } else {
        const f32 inverseLength = 1.0f / xLength;
        x = {inverseLength * x.x, inverseLength * x.y, inverseLength * x.z};
    }

    y = {z.y * x.z - z.z * x.y, z.z * x.x - z.x * x.z, z.x * x.y - z.y * x.x};
    rows[0] = x;
    rows[1] = y;
    rows[2] = z;
}

struct Quat {
    f32 x = 0, y = 0, z = 0, w = 1;
};

// 0x102FFCF0: a frame whose Z is the unit of `z` (zero for a zero one), its X the unit of a
// perpendicular made from z's smallest (signed) component's axis ((0, −z.z, z.y) for x, (−z.z, 0,
// z.x) for y, (−z.y, z.x, 0) for z; zero when null), its Y = Z × X; no translation
inline Gear::Mat4 frameFromZ(Gear::Vec3 z0) {
    Gear::Mat4 m;
    f32* p = m.m;
    const f32 zLength = std::sqrt(z0.x * z0.x + z0.y * z0.y + z0.z * z0.z);

    if (zLength == 0.0f) {
        p[10] = p[9] = p[8] = 0.0f;
    } else {
        const f32 inverseLength = 1.0f / zLength;
        p[8] = z0.x * inverseLength;
        p[9] = z0.y * inverseLength;
        p[10] = z0.z * inverseLength;
    }

    const f32 zz = p[10];
    const f32 zy = p[9];
    const f32 zx = p[8];
    f32 smallest = zz;

    if (0.0f <= zz - zy) smallest = zy;
    if (0.0f <= smallest - zx) smallest = zx;

    // The perpendicular (b, a, c) as the decompile names it: (f8, f4, f9); perpX = b, perpY = a, perpZ = c
    f32 perpY;
    f32 perpX;
    f32 perpZ;

    if (smallest == zx) {
        perpY = -zz;
        perpX = 0.0f;
        perpZ = zy;
    } else if (smallest == zy) {
        perpY = 0.0f;
        perpX = -zz;
        perpZ = zx;
    } else {
        perpY = zx;
        perpX = -zy;
        perpZ = 0.0f;
    }

    const f32 perpLength = std::sqrt(perpY * perpY + perpX * perpX + perpZ * perpZ);
    if (perpLength == 0.0f) {
        p[2] = p[1] = p[0] = 0.0f;
    } else {
        const f32 inverseLength = 1.0f / perpLength;
        p[0] = perpX * inverseLength;
        p[1] = perpY * inverseLength;
        p[2] = perpZ * inverseLength;
    }

    p[5] = p[0] * p[10] - zx * p[2];
    p[4] = p[9] * p[2] - p[1] * p[10];
    p[6] = p[1] * zx - p[9] * p[0];
    p[11] = p[7] = p[3] = 0.0f;
    p[15] = 1.0f;
    p[14] = p[13] = p[12] = 0.0f;

    return m;
}

// 0x10301A50: the rotation of a matrix as a unit quaternion.
inline Quat quatFromMatrix(const Gear::Mat4& matrix) {
    // Which diagonal element is the largest, when the trace is not positive (x = 1, y = 2, z = 3)
    constexpr int kLargestX = 1;
    constexpr int kLargestY = 2;
    constexpr int kLargestZ = 3;

    const f32* m = matrix.m;
    const f32 m00 = m[0];
    const f32 m11 = m[5];
    const f32 m22 = m[10];
    const f32 trace = m00 + m11 + m22;
    Quat q;

    if (trace > 0.0f) {
        const f32 root = std::sqrt(trace + 1.0f);
        const f32 factor = 0.5f / root;

        q.w = root * 0.5f;
        q.x = (m[6] - m[9]) * factor;
        q.y = (m[8] - m[2]) * factor;
        q.z = (m[1] - m[4]) * factor;
    } else {
        int largest;
        if (m00 < m11) {
            largest = m11 < m22 ? kLargestZ : kLargestY;
        } else {
            largest = m00 < m22 ? kLargestZ : kLargestX;
        }

        if (largest == kLargestX) {
            const f32 root = std::sqrt(m00 + 1.0f - m11 - m22);
            const f32 factor = 0.5f / root;

            q.x = root * 0.5f;
            q.y = (m[4] + m[1]) * factor;
            q.z = (m[8] + m[2]) * factor;
            q.w = (m[6] - m[9]) * factor;
        } else if (largest == kLargestY) {
            const f32 root = std::sqrt(1.0f - m00 + m11 - m22);
            const f32 factor = 0.5f / root;

            q.y = root * 0.5f;
            q.z = (m[9] + m[6]) * factor;
            q.x = (m[4] + m[1]) * factor;
            q.w = (m[8] - m[2]) * factor;
        } else {
            const f32 root = std::sqrt(1.0f - m00 - m11 + m22);
            const f32 factor = 0.5f / root;

            q.z = root * 0.5f;
            q.x = (m[8] + m[2]) * factor;
            q.y = (m[9] + m[6]) * factor;
            q.w = (m[1] - m[4]) * factor;
        }
    }

    const f32 inverseNorm = 1.0f / std::sqrt(q.y * q.y + q.x * q.x + q.z * q.z + q.w * q.w);
    return {q.x * inverseNorm, q.y * inverseNorm, q.z * inverseNorm, q.w * inverseNorm};
}

// 0x10301CE0: from `a` toward `b` by t, the shortest way (b negated when the dot product is
// negative). Within 1e-7 of the same rotation, or at an angle of exactly 0, it's `a` unchanged.
inline Quat quatSlerp(const Quat& a, const Quat& b, f32 t) {
    f32 dot = b.x * a.x + b.y * a.y + b.z * a.z + b.w * a.w;
    Quat shortest = b;
    if (dot > 1.0f) {
        dot = 1.0f;
    } else if (dot < -1.0f || dot < 0.0f) {
        dot = dot < -1.0f ? 1.0f : -dot;
        shortest = {b.x * -1.0f, b.y * -1.0f, b.z * -1.0f, b.w * -1.0f};
    }

    if (!(std::fabs(dot - 1.0f) > 1e-7f)) return a;

    const f32 theta = std::acos(dot);
    const f32 invSin = 1.0f / std::sqrt(1.0f - dot * dot);
    if (theta == 0.0f) return a;

    const f32 weightA = std::sin((1.0f - t) * theta) * invSin;
    const f32 weightB = std::sin(theta * t) * invSin;
    const Quat blended{
        weightB * shortest.x + a.x * weightA,
        weightB * shortest.y + a.y * weightA,
        weightB * shortest.z + a.z * weightA,
        weightB * shortest.w + a.w * weightA,
    };
    const f32 inverseNorm =
        1.0f / std::sqrt(blended.y * blended.y + blended.x * blended.x + blended.z * blended.z + blended.w * blended.w);

    return {blended.x * inverseNorm, blended.y * inverseNorm, blended.z * inverseNorm, blended.w * inverseNorm};
}

// 0x10301F40: the rotation matrix of a unit quaternion, with no translation.
inline Gear::Mat4 matrixFromQuat(const Quat& q) {
    const f32 x2 = q.x * 2.0f;
    const f32 halfMinusXX = 0.5f - x2 * q.x;
    const f32 xy2 = q.y * x2;
    const f32 xz2 = q.z * x2;
    const f32 xw2 = q.w * x2;
    const f32 y2 = q.y * 2.0f;
    const f32 yz2 = y2 * q.z;
    const f32 yy2 = y2 * q.y;
    const f32 yw2 = y2 * q.w;
    const f32 z2 = q.z * 2.0f;
    const f32 halfMinusYY = 0.5f - yy2;
    const f32 zz2 = z2 * q.z;
    const f32 zw2 = z2 * q.w;
    const f32 halfMinusZZ = 0.5f - zz2;
    Gear::Mat4 m;

    m.m[0] = halfMinusZZ + halfMinusYY;
    m.m[1] = zw2 + xy2;
    m.m[2] = xz2 - yw2;
    m.m[3] = 0;
    m.m[4] = xy2 - zw2;
    m.m[5] = halfMinusZZ + halfMinusXX;
    m.m[6] = yz2 + xw2;
    m.m[7] = 0;
    m.m[8] = yw2 + xz2;
    m.m[9] = yz2 - xw2;
    m.m[10] = halfMinusYY + halfMinusXX;
    m.m[11] = 0;
    m.m[12] = m.m[13] = m.m[14] = 0;
    m.m[15] = 1;

    return m;
}

// 0x102FEFB0 -> 0x10301CA0: the rotation from `from` toward `to` by t, through their quaternions
// (so even t = 1 gives `to`'s rotation rebuilt from its quaternion); no translation.
inline Gear::Mat4 matrixSlerp(const Gear::Mat4& from, const Gear::Mat4& to, f32 t) {
    return matrixFromQuat(quatSlerp(quatFromMatrix(from), quatFromMatrix(to), t));
}

// 0x10012790 (thiscall on the result): a then b in the DLL's rows: a's axes through b's 3x3, a's
// translation through it plus b's; the bottom row (0, 0, 0, 1). Safe when the result is a or b.
// (a and b are the element arrays of A and B, o the result's.)
inline Gear::Mat4 mulRows(const Gear::Mat4& A, const Gear::Mat4& B) {
    const f32* a = A.m;
    const f32* b = B.m;
    Gear::Mat4 result;
    f32* o = result.m;

    o[13] = ((a[12] * b[1] + a[13] * b[5]) + b[9] * a[14]) + b[13];
    o[14] = ((b[2] * a[12] + b[6] * a[13]) + a[14] * b[10]) + b[14];
    o[12] = ((a[12] * b[0] + b[4] * a[13]) + a[14] * b[8]) + b[12];
    o[5] = (a[4] * b[1] + a[5] * b[5]) + a[6] * b[9];
    o[8] = (a[8] * b[0] + a[9] * b[4]) + a[10] * b[8];
    o[1] = (a[0] * b[1] + a[1] * b[5]) + a[2] * b[9];
    o[2] = (a[0] * b[2] + a[1] * b[6]) + a[2] * b[10];
    o[4] = (a[4] * b[0] + a[5] * b[4]) + a[6] * b[8];
    o[0] = (a[0] * b[0] + a[1] * b[4]) + a[2] * b[8];
    o[6] = (a[4] * b[2] + a[5] * b[6]) + a[6] * b[10];
    o[9] = (a[8] * b[1] + a[9] * b[5]) + a[10] * b[9];
    o[10] = (a[8] * b[2] + a[9] * b[6]) + a[10] * b[10];
    o[3] = o[7] = o[11] = 0.0f;
    o[15] = 1.0f;

    return result;
}

// 0x100246B0 (thiscall: into `this`): the inverse of a rigid frame, its 3x3 transposed and the
// translation −T taken back through it
inline Gear::Mat4 rigidInverseRows(const Gear::Mat4& frame) {
    const f32* m = frame.m;
    Gear::Mat4 result;
    f32* o = result.m;

    o[0] = m[0];
    o[5] = m[5];
    o[10] = m[10];
    o[1] = m[4];
    o[2] = m[8];
    o[4] = m[1];
    o[6] = m[9];
    o[8] = m[2];
    o[9] = m[6];

    const f32 negX = -m[12];
    const f32 negY = -m[13];
    const f32 negZ = -m[14];

    o[11] = o[7] = o[3] = 0.0f;
    o[15] = 1.0f;
    o[12] = (o[0] * negX + negY * m[1]) + m[2] * negZ;
    o[13] = (o[1] * negX + negY * o[5]) + m[6] * negZ;
    o[14] = (o[6] * negY + negX * o[2]) + o[10] * negZ;

    return result;
}

// 0x1005F560: the inverse of an affine matrix: its 3x3 by cofactors over the determinant (the
// identity when it's 0), the translation −T through it
inline Gear::Mat4 inverseRows(const Gear::Mat4& matrix) {
    const f32* m = matrix.m;
    const f32 c01 = m[6] * m[8] - m[4] * m[10];
    const f32 c00 = m[5] * m[10] - m[9] * m[6];
    const f32 c02 = m[9] * m[4] - m[5] * m[8];
    const f32 determinant = (m[0] * c00 + m[1] * c01) + m[2] * c02;

    // The inverse's 3x3 (rRC: row R, column C): the identity until the determinant is known to be non-zero
    f32 r00 = 1;
    f32 r01 = 0;
    f32 r02 = 0;
    f32 r10 = 0;
    f32 r11 = 1;
    f32 r12 = 0;
    f32 r20 = 0;
    f32 r21 = 0;
    f32 r22 = 1;

    if (determinant != 0.0f) {
        const f32 inverseDeterminant = 1.0f / determinant;
        r01 = (m[2] * m[9] - m[1] * m[10]) * inverseDeterminant;
        r00 = c00 * inverseDeterminant;
        r20 = c02 * inverseDeterminant;
        r10 = c01 * inverseDeterminant;
        r02 = (m[1] * m[6] - m[2] * m[5]) * inverseDeterminant;
        r11 = (m[0] * m[10] - m[2] * m[8]) * inverseDeterminant;
        r12 = (m[2] * m[4] - m[0] * m[6]) * inverseDeterminant;
        r21 = (m[1] * m[8] - m[0] * m[9]) * inverseDeterminant;
        r22 = (m[0] * m[5] - m[1] * m[4]) * inverseDeterminant;
    }

    const f32 negY = -m[13];
    const f32 negX = -m[12];
    const f32 negZ = -m[14];
    Gear::Mat4 result;
    f32* o = result.m;

    o[0] = r00;
    o[1] = r01;
    o[2] = r02;
    o[3] = 0.0f;
    o[4] = r10;
    o[5] = r11;
    o[6] = r12;
    o[7] = 0.0f;
    o[8] = r20;
    o[9] = r21;
    o[10] = r22;
    o[11] = 0.0f;
    o[12] = (negY * r10 + negX * r00) + r20 * negZ;
    o[13] = (negY * r11 + negX * r01) + r21 * negZ;
    o[14] = (negY * r12 + negX * r02) + r22 * negZ;
    o[15] = 1.0f;

    return result;
}

// 0x102FF480: the rotation of `angle` about the unit `axis`, through its half-angle quaternion
inline Gear::Mat4 axisRotation(Gear::Vec3 axis, f32 angle) {
    const f32 halfAngle = angle * 0.5f;
    const f32 sine = std::sin(halfAngle);
    const f32 qx = axis.x * sine;
    const f32 qy = axis.y * sine;
    const f32 qz = axis.z * sine;
    const f32 w = std::cos(halfAngle);
    const f32 z2 = qz * 2.0f;
    const f32 x2 = qx * 2.0f;
    const f32 y2 = qy * 2.0f;
    const f32 xw2 = x2 * w;
    const f32 xx2 = x2 * qx;
    const f32 yw2 = y2 * w;
    const f32 zw2 = z2 * w;
    const f32 yy2 = y2 * qy;
    const f32 yz2 = z2 * qy;
    const f32 zz2 = z2 * qz;
    const f32 xy2 = y2 * qx;
    const f32 xz2 = z2 * qx;
    Gear::Mat4 result;
    f32* o = result.m;

    o[0] = 1.0f - (zz2 + yy2);
    o[1] = xy2 + zw2;
    o[2] = xz2 - yw2;
    o[3] = 0.0f;
    o[4] = xy2 - zw2;
    o[5] = 1.0f - (zz2 + xx2);
    o[6] = yz2 + xw2;
    o[7] = 0.0f;
    o[8] = xz2 + yw2;
    o[9] = yz2 - xw2;
    o[10] = 1.0f - (yy2 + xx2);
    o[11] = 0.0f;
    o[12] = o[13] = o[14] = 0.0f;
    o[15] = 1.0f;

    return result;
}

// 0x103000A0 (cdecl: out, in, angle, axis): `frame` turned by `angle` about `axis` read through its own 3x3 (the axis
// as a row vector times the rows: its first row for (1, 0, 0), its third for (0, 0, 1)), normalised (zero when its
// length is), then the rotation's matrix (0x102FF480) before the frame in the DLL's rows; the translation is the
// frame's
inline Gear::Mat4 turnAbout(const Gear::Mat4& frame, f32 angle, Gear::Vec3 axis) {
    const f32* m = frame.m;
    const f32 x = axis.x * m[0] + axis.y * m[1] + axis.z * m[2];
    const f32 y = axis.x * m[4] + axis.y * m[5] + axis.z * m[6];
    const f32 z = axis.y * m[9] + axis.x * m[8] + axis.z * m[10];
    const f32 length = std::sqrt(y * y + x * x + z * z);

    Gear::Vec3 unit{0.0f, 0.0f, 0.0f};
    if (length != 0.0f) {
        const f32 inverseLength = 1.0f / length;
        unit = {inverseLength * x, inverseLength * y, inverseLength * z};
    }

    return mulRows(axisRotation(unit, angle), frame);
}

// 0x102FF610: the same rotation about the line through `p`
inline Gear::Mat4 rotationAbout(Gear::Vec3 p, Gear::Vec3 axis, f32 angle) {
    Gear::Mat4 result = axisRotation(axis, angle);
    f32* o = result.m;

    o[12] = ((p.x - o[0] * p.x) - o[4] * p.y) - o[8] * p.z;
    o[13] = ((p.y - o[1] * p.x) - o[5] * p.y) - o[9] * p.z;
    o[14] = ((p.z - o[2] * p.x) - o[6] * p.y) - o[10] * p.z;

    return result;
}

// 0x10301500: `v` turned by `angle` about `axis` (any length): its part along the axis (a, the dot
// product over the axis's squared length) kept, the rest (p) as p cos + (n × p)' sin with n the
// unit axis (zero for a null one) and (n × p)' = (n.z p.y − n.y p.z, n.x p.z − n.z p.x,
// n.y p.x − n.x p.y), i.e. p × n: the turn is clockwise about the axis
inline Gear::Vec3 turnAbout(Gear::Vec3 v, f32 angle, Gear::Vec3 axis) {
    const f32 axisLength2 = (axis.x * axis.x + axis.y * axis.y) + axis.z * axis.z;
    const f32 alongFactor = ((axis.x * v.x + axis.y * v.y) + axis.z * v.z) / axisLength2;
    const f32 ax = axis.x * alongFactor;
    const f32 ay = axis.y * alongFactor;
    const f32 az = axis.z * alongFactor;
    const f32 px = v.x - ax;
    const f32 py = v.y - ay;
    const f32 pz = v.z - az;
    const f32 cosine = std::cos(angle);
    const f32 cx = cosine * px;
    const f32 cy = cosine * py;
    const f32 cz = cosine * pz;
    const f32 axisLength = std::sqrt(axisLength2);
    f32 nx = 0.0f;
    f32 ny = 0.0f;
    f32 nz = 0.0f;

    if (axisLength != 0.0f) {
        const f32 inverseLength = 1.0f / axisLength;
        nx = axis.x * inverseLength;
        ny = axis.y * inverseLength;
        nz = axis.z * inverseLength;
    }

    const f32 qx = nz * py - ny * pz;
    const f32 qy = nx * pz - nz * px;
    const f32 qz = ny * px - nx * py;
    const f32 sine = std::sin(angle);

    return {(sine * qx + cx) + ax, (sine * qy + cy) + ay, (sine * qz + cz) + az};
}

// 0x10300540: the angle from a to b (acos of their cosine, 0 for a null one, kept to −1..1),
// negative when a × b points against `axis`
inline f32 signedAngle(Gear::Vec3 a, Gear::Vec3 b, Gear::Vec3 axis) {
    const f32 lengthSquaredB = (b.x * b.x + b.y * b.y) + b.z * b.z;
    const f32 lengthSquaredA = (a.x * a.x + a.y * a.y) + a.z * a.z;
    const f32 lengthProduct = lengthSquaredB * lengthSquaredA;
    f32 cosine = (a.x * b.x + a.y * b.y) + a.z * b.z;

    if (!(-lengthProduct < 0.0f)) {
        cosine = 0.0f;
    } else {
        cosine = cosine / std::sqrt(lengthProduct);
    }

    f32 clampedCosine = -1.0f;
    if (0.0f <= cosine - -1.0f) clampedCosine = cosine;
    if (1.0f - cosine < 0.0f) clampedCosine = 1.0f;

    const f32 crossX = a.y * b.z - a.z * b.y;
    const f32 crossY = a.z * b.x - a.x * b.z;
    const f32 crossZ = a.x * b.y - a.y * b.x;
    const f32 angle = std::acos(clampedCosine);

    return (axis.y * crossY + axis.x * crossX) + axis.z * crossZ < 0.0f ? -angle : angle;
}

// 0x10049040: every component of a − b within eps
inline bool near3(Gear::Vec3 a, Gear::Vec3 b, f32 eps) {
    return std::fabs(a.x - b.x) <= eps && std::fabs(a.y - b.y) <= eps && std::fabs(a.z - b.z) <= eps;
}

// 0x102FF0C0's angles of a direction `s` (the function takes a matrix's Y row, its sight; the
// zombie's look-at, 0x100CF7C0, runs the same code inline on its look): straight up or down (|x|
// and |y| below 1e−7) the pitch is −π/2 for z > 0, else π/2, and the yaw 0; else, n the
// direction made horizontal ((x, y, 0) over √(y² + x²), zero for a zero length), the pitch is the
// angle from s to n about X and the yaw from n to Y about Z (0x10300540)
inline void sightAngles(Gear::Vec3 s, f32* yaw, f32* pitch) {
    constexpr f32 kHalfPi = 1.5707964f;

    if (std::fabs(s.x) < 1e-07f && std::fabs(s.y) < 1e-07f) {
        *pitch = 0.0f < s.z ? -kHalfPi : kHalfPi;
        *yaw = 0.0f;
        return;
    }

    const f32 horizontalLength = std::sqrt(s.y * s.y + s.x * s.x);
    Gear::Vec3 n{};
    if (horizontalLength != 0.0f) {
        const f32 inverseLength = 1.0f / horizontalLength;
        n = {inverseLength * s.x, inverseLength * s.y, inverseLength * 0.0f};
    }

    *pitch = signedAngle(s, n, {1.0f, 0.0f, 0.0f});  // DAT_1035C0D0
    *yaw = signedAngle(n, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f});  // DAT_1035C0DC, DAT_1035C0E8
}

// 0x102FF000: Euler angles of the three rotation rows. The SSE atan2 wrapper
// takes its numerator in xmm0 and denominator in xmm1 (0x102FF01C..0x102FF0AF).
inline Gear::Vec3 matrixAngles(const Gear::Mat4& m) {
    constexpr f32 kHalfPi = 1.5707964f;
    constexpr f32 kGimbalLock = 0.999f;  // |m[2]| above this: the pitch is ±π/2 and the yaw is lost

    if (std::fabs(m.m[2]) > kGimbalLock) {
        return {f32(std::atan2(-double(m.m[9]), double(m.m[5]))), m.m[2] * kHalfPi, 0};
    }

    return {f32(std::atan2(double(m.m[6]), double(m.m[10]))), -std::asin(m.m[2]),
            f32(std::atan2(double(m.m[1]), double(m.m[0])))};
}

// 0x102FF2B0: the rotation of the Euler angles e (an angle within 1e−7 of zero, or a NaN, taken
// as cos 1 and sin 0; else cosf, sinf): X = (c2 c1, s2 c1, −s1), Y = ((s1 s0) c2 − s2 c0,
// (s1 s0) s2 + c2 c0, c1 s0), Z = ((s1 c0) c2 + s2 s0, (s1 c0) s2 − c2 s0, c1 c0); no translation
// (ci, si: the cosine and sine of e's component i)
inline Gear::Mat4 eulerRotation(Gear::Vec3 e) {
    f32 c0 = 1.0f;
    f32 s0 = 0.0f;
    f32 c1 = 1.0f;
    f32 s1 = 0.0f;
    f32 c2 = 1.0f;
    f32 s2 = 0.0f;

    if (std::fabs(e.x) > 1e-07f) {
        c0 = std::cos(e.x);
        s0 = std::sin(e.x);
    }

    if (std::fabs(e.y) > 1e-07f) {
        c1 = std::cos(e.y);
        s1 = std::sin(e.y);
    }

    if (std::fabs(e.z) > 1e-07f) {
        c2 = std::cos(e.z);
        s2 = std::sin(e.z);
    }

    Gear::Mat4 result;
    f32* o = result.m;

    o[0] = c2 * c1;
    o[1] = s2 * c1;
    o[2] = -s1;
    o[4] = (s1 * s0) * c2 - s2 * c0;
    o[5] = (s1 * s0) * s2 + c2 * c0;
    o[6] = c1 * s0;
    o[8] = (s1 * c0) * c2 + s2 * s0;
    o[9] = (s1 * c0) * s2 - c2 * s0;
    o[10] = c1 * c0;
    o[3] = o[7] = o[11] = o[12] = o[13] = o[14] = 0.0f;
    o[15] = 1.0f;

    return result;
}

// 0x100247F0: a vector in a frame's axes, through its rigid inverse (0x100246B0): (v·X, v·Y, v·Z)
inline Gear::Vec3 vecInFrame(const Gear::Mat4& f, Gear::Vec3 v) {
    const f32* m = f.m;
    return {(v.y * m[1] + v.x * m[0]) + v.z * m[2], (v.x * m[4] + v.y * m[5]) + v.z * m[6],
            (v.x * m[8] + v.y * m[9]) + v.z * m[10]};
}

// 0x10300CD0: v kept within `angle` of the axis. The axis is normalised in place (zero for a zero
// length); inside the cone (cos(angle) < (v · axis) / |v|) the result is v, else the axis turned
// toward v by `angle`, at v's length: (axis cos + n sin) |v|, n the unit (axis × v) × axis (zero
// for a zero length). A zero v gives zero.
inline Gear::Vec3 coneClamp(Gear::Vec3 v, Gear::Vec3& axis, f32 angle) {
    const f32 axisLength = std::sqrt((axis.x * axis.x + axis.y * axis.y) + axis.z * axis.z);
    if (axisLength != 0.0f) {
        const f32 inverseLength = 1.0f / axisLength;
        axis = {inverseLength * axis.x, inverseLength * axis.y, inverseLength * axis.z};
    } else {
        axis = {};
    }

    const Gear::Vec3 a = axis;
    const f32 vLength = std::sqrt((v.x * v.x + v.y * v.y) + v.z * v.z);
    const f32 cosine = std::cos(angle);

    if (((v.x * a.x + v.y * a.y) + v.z * a.z) / vLength > cosine) return v;

    const Gear::Vec3 vCrossAxis{v.z * a.y - v.y * a.z, v.x * a.z - v.z * a.x, v.y * a.x - v.x * a.y};
    const Gear::Vec3 perpendicular{a.z * vCrossAxis.y - a.y * vCrossAxis.z, a.x * vCrossAxis.z - a.z * vCrossAxis.x,
                                   a.y * vCrossAxis.x - a.x * vCrossAxis.y};
    const f32 perpendicularLength = std::sqrt((perpendicular.y * perpendicular.y + perpendicular.x * perpendicular.x) +
                                              perpendicular.z * perpendicular.z);
    Gear::Vec3 n{};

    if (perpendicularLength != 0.0f) {
        const f32 inverseLength = 1.0f / perpendicularLength;
        n = {inverseLength * perpendicular.x, inverseLength * perpendicular.y, inverseLength * perpendicular.z};
    }

    const f32 sine = std::sin(angle);
    return {(a.x * cosine + sine * n.x) * vLength, (a.y * cosine + sine * n.y) * vLength,
            (a.z * cosine + sine * n.z) * vLength};
}

}  // namespace Rabbids
