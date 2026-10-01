#include "mot/rotation.h"

#include "crt/libm.h"

namespace mot {

Matrix3 axisAngle(Vec3 axis, f32 angle) {
    const f32 half = angle * 0.5f;
    const f32 s = crt::libm_sse2_sinf(half);
    const f32 qx = axis.x * s, qy = axis.y * s, qz = axis.z * s;
    const f32 w = crt::libm_sse2_cosf(half);
    const f32 x2 = qx * 2.0f, y2 = qy * 2.0f, z2 = qz * 2.0f;
    const f32 wz = w * z2, wy = w * y2, wx = w * x2;
    const f32 yy = y2 * qy, xx = x2 * qx, zz = qz * z2;
    const f32 yz = z2 * qy, xy = y2 * qx, xz = z2 * qx;
    return {{{1.0f - (zz + yy), xy + wz, xz - wy}, {xy - wz, 1.0f - (zz + xx), yz + wx}, {xz + wy, yz - wx, 1.0f - (yy + xx)}}};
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

}  // namespace mot
