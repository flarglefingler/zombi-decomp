#include "MotionLibrary/Rotation.h"

#include <cmath>

#include "CRuntime/Libm.h"

namespace LyN::MotionLibrary {

Matrix3 axisAngle(Vec3 axis, f32 angle) {
    const f32 half = angle * 0.5f;
    const f32 s = LyN::CRuntime::libm_sse2_sinf(half);
    const f32 qx = axis.x * s, qy = axis.y * s, qz = axis.z * s;
    const f32 w = LyN::CRuntime::libm_sse2_cosf(half);
    const f32 x2 = qx * 2.0f, y2 = qy * 2.0f, z2 = qz * 2.0f;
    const f32 wz = w * z2, wy = w * y2, wx = w * x2;
    const f32 yy = y2 * qy, xx = x2 * qx, zz = qz * z2;
    const f32 yz = z2 * qy, xy = y2 * qx, xz = z2 * qx;

    return {{{1.0f - (zz + yy), xy + wz, xz - wy},
             {xy - wz, 1.0f - (zz + xx), yz + wx},
             {xz + wy, yz - wx, 1.0f - (yy + xx)}}};
}

Matrix3 product(const Matrix3& l, const Matrix3& r) {
    Matrix3 out;
    for (int i = 0; i < 3; i++) {
        const Vec3& a = l.row[i];
        out.row[i] = {(a.x * r.row[0].x + a.y * r.row[1].x) + a.z * r.row[2].x,
                      (a.x * r.row[0].y + a.y * r.row[1].y) + a.z * r.row[2].y,
                      (a.x * r.row[0].z + a.y * r.row[1].z) + a.z * r.row[2].z};
    }

    return out;
}

Matrix3 invert(const Matrix3& m) {
    const f32 a0 = m.row[0].x, a1 = m.row[0].y, a2 = m.row[0].z;
    const f32 a4 = m.row[1].x, a5 = m.row[1].y, a6 = m.row[1].z;
    const f32 a8 = m.row[2].x, a9 = m.row[2].y, a10 = m.row[2].z;
    const f32 c00 = a5 * a10 - a6 * a9;
    const f32 t1 = a2 * a9, t2 = a1 * a10;
    const f32 c02 = a1 * a6 - a2 * a5;
    const f32 det = (a0 * c00 - (t2 - t1) * a4) + a8 * c02;
    const f32 c01 = t1 - t2;
    const f32 c10 = a8 * a6 - a4 * a10;
    const f32 c11 = a0 * a10 - a8 * a2;
    const f32 c12 = a4 * a2 - a0 * a6;
    const f32 c20 = a4 * a9 - a8 * a5;
    const f32 c21 = a8 * a1 - a0 * a9;
    const f32 c22 = a0 * a5 - a4 * a1;

    if (!(9.9999997e-07f < std::fabs(det - 1.0f))) return {{{c00, c01, c02}, {c10, c11, c12}, {c20, c21, c22}}};
    const f32 inv = 1.0f / det;
    return {{{inv * c00, inv * c01, inv * c02}, {inv * c10, inv * c11, inv * c12}, {inv * c20, inv * c21, inv * c22}}};
}

V4 angleAbout(V4 a, V4 b, V4 c) {
    const V4 n = cross4(a, c);
    const f32 cosine = (b * c).hsumYXZ();
    const f32 sine = (b * n).hsumYXZ();

    return V4::splat(f32(LyN::CRuntime::libm_sse2_atan2(f64(sine), f64(cosine))));
}

Quaternion quaternionOf(const Matrix3& m) {
    const f32 m00 = m.row[0].x, m01 = m.row[0].y, m02 = m.row[0].z;
    const f32 m10 = m.row[1].x, m11 = m.row[1].y, m12 = m.row[1].z;
    const f32 m20 = m.row[2].x, m21 = m.row[2].y, m22 = m.row[2].z;
    const f32 a = (m00 - m11) - m22, b = (m11 - m00) - m22, c = (m22 - m00) - m11;
    f32 big = (m11 + m00) + m22;
    int pick = 0;

    if (a > big) big = a, pick = 1;
    if (b > big) big = b, pick = 2;
    if (c > big) big = c, pick = 3;
    const f32 s = std::sqrt(big + 1.0f) * 0.5f;
    const f32 k = 0.25f / s;
    Quaternion q;

    switch (pick) {
        case 0:
            q = {(m12 - m21) * k, (m20 - m02) * k, (m01 - m10) * k, s};
            break;
        case 1:
            q = {s, (m10 + m01) * k, (m20 + m02) * k, (m12 - m21) * k};
            break;
        case 2:
            q = {(m10 + m01) * k, s, (m21 + m12) * k, (m20 - m02) * k};
            break;
        default:
            q = {(m20 + m02) * k, (m21 + m12) * k, s, (m01 - m10) * k};
            break;
    }

    return q;
}

}  // namespace LyN::MotionLibrary
