#include "K3D/texture_projector.h"

#include <cmath>

namespace LyN::K3D {

namespace {

Gear::Vec3 unit(Gear::Vec3 v) {  // 0x498B70 / 0x498C00: a zero vector stays zero
    const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (l == 0.0f) return {};
    const f32 inv = 1.0f / l;
    return {v.x * inv, inv * v.y, v.z * inv};
}

Gear::Vec3 crossRows(Gear::Vec3 a, Gear::Vec3 b) {  // 0x498B10: a × b
    return {a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
}

// A 4x4 in the DLL's rows (m[4 i + j]: row i, column j), in double
struct Rows {
    double m[16];
};

Rows mul(const Rows& a, const Rows& b) {
    Rows r{};
    for (int i = 0; i < 4; i++)
        for (int j = 0; j < 4; j++) {
            double s = 0;
            for (int k = 0; k < 4; k++) s += a.m[4 * i + k] * b.m[4 * k + j];
            r.m[4 * i + j] = s;
        }

    return r;
}

// 0x478470: the general inverse (the identity when the determinant is 0)
Rows inverse(const Rows& a) {
    const double* m = a.m;
    double inv[16];
    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] +
             m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] -
             m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] +
             m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] -
              m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] -
             m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] +
             m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] -
             m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] +
              m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] +
             m[13] * m[2] * m[7] - m[13] * m[3] * m[6];

    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] -
             m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] +
              m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] -
              m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] -
             m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] +
             m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] -
              m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] -
              m[8] * m[2] * m[5];
    const double det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    Rows r{};
    if (det == 0.0) {
        for (int i = 0; i < 4; i++) r.m[5 * i] = 1;
        return r;
    }

    for (int i = 0; i < 16; i++) r.m[i] = inv[i] / det;
    return r;
}

}  // namespace

Gear::Mat4 projectorMatrix(const TextureProjectorDesc& d) {
    Gear::Mat4 matrix;
    const Gear::Vec3 dir = unit(d.direction);
    if (d.matrix[15] == 0.0f) {
        // 0xB63390(dir, (0, 0, 1) DAT_00DB9350): Z the direction, Y up, X = Y × Z (Y.x + 1 when
        // that's within 1e-7 of zero), normalised, Y = Z × X
        const Gear::Vec3 z = dir;
        Gear::Vec3 y{0, 0, 1};
        Gear::Vec3 x = crossRows(y, z);

        if (std::fabs(x.x) <= 1e-7f && std::fabs(x.y) <= 1e-7f && std::fabs(x.z) <= 1e-7f) {
            y.x = y.x + 1.0f;
            x = crossRows(y, z);
        }

        x = unit(x);
        y = crossRows(z, x);

        // 0xB63EA0(roll, dir): the axis in the frame's own axes (0x4792C0, 0x479230), normalised,
        // its quaternion's rotation (0xB62C90) applied before the frame (0x4B0EE0)
        const Gear::Vec3 a = unit({x.x * dir.x + x.y * dir.y + x.z * dir.z, y.x * dir.x + y.y * dir.y + y.z * dir.z,
                                   z.x * dir.x + z.y * dir.y + z.z * dir.z});
        const f32 h = d.roll * 0.5f;
        const f32 s = std::sin(h), c = std::cos(h);
        const f32 qx = a.x * s, qy = a.y * s, qz = a.z * s;
        const f32 r[9] = {1.0f - (qy * qy * 2.0f + qz * qz * 2.0f), qx * qy * 2.0f + c * qz * 2.0f,
                          qx * qz * 2.0f - c * qy * 2.0f,           qx * qy * 2.0f - c * qz * 2.0f,
                          1.0f - (qx * qx * 2.0f + qz * qz * 2.0f), qy * qz * 2.0f + c * qx * 2.0f,
                          qx * qz * 2.0f + c * qy * 2.0f,           qy * qz * 2.0f - c * qx * 2.0f,
                          1.0f - (qx * qx * 2.0f + qy * qy * 2.0f)};
        const Gear::Vec3 axes[3] = {x, y, z};

        for (int i = 0; i < 3; i++) {
            const Gear::Vec3 row = axes[0] * r[3 * i] + axes[1] * r[3 * i + 1] + axes[2] * r[3 * i + 2];
            matrix.m[4 * i] = row.x;
            matrix.m[4 * i + 1] = row.y;
            matrix.m[4 * i + 2] = row.z;
            matrix.m[4 * i + 3] = 0;
        }

        matrix.m[12] = d.origin.x;
        matrix.m[13] = d.origin.y;
        matrix.m[14] = d.origin.z;
        matrix.m[15] = 1;
    } else {
        for (int i = 0; i < 16; i++) matrix.m[i] = d.matrix[i];
    }

    return matrix;
}

void TextureProjector::fill(const TextureProjectorDesc& d) {
    // 0x523F20
    matrix = projectorMatrix(d);
    texture = d.texture;  // 0x523370 (the texture object, resolved by key)
    halfWidth = d.width * 0.5f;
    halfHeight = d.height * 0.5f;
    nearPlane = d.nearPlane;
    farPlane = d.farPlane;
    fadeFraction = d.fadeFraction;
    lifetime = d.lifetime;
    fadeTime = d.fadeTime;
    spotAttenuation = d.spotAttenuation;
    spotId = d.spotId;
    alpha = d.alpha;
    textureMatrixBuild();  // 0x5233D0
}

void TextureProjector::textureMatrixBuild() {
    // 0x522920: inverse(matrix) (0x478470) × the box's orthographic projection (0xB63A40) × the
    // bias (u = 0.5x + 0.5, v = 0.5y + 0.5, w = 2z − 1), in rows (0x478AA0)
    Rows world{};
    for (int i = 0; i < 16; i++) world.m[i] = matrix.m[i];
    const double l = -halfWidth, r = halfWidth, b = -halfHeight, t = halfHeight, n = nearPlane, f = farPlane;
    Rows ortho{};
    ortho.m[0] = 2.0 / (r - l);
    ortho.m[5] = 2.0 / (t - b);
    ortho.m[10] = 1.0 / (f - n);
    ortho.m[12] = (l + r) / (l - r);
    ortho.m[13] = (t + b) / (b - t);
    ortho.m[14] = n / (n - f);
    ortho.m[15] = 1.0;
    Rows bias{};
    bias.m[0] = 0.5;
    bias.m[5] = 0.5;
    bias.m[10] = 2.0;
    bias.m[12] = 0.5;
    bias.m[13] = 0.5;
    bias.m[14] = -1.0;
    bias.m[15] = 1.0;
    const Rows w2t = mul(mul(inverse(world), ortho), bias);
    for (int i = 0; i < 16; i++) worldToTexture.m[i] = f32(w2t.m[i]);
}

WorldBox TextureProjector::worldBox() const {
    const Gear::Vec3 x{matrix.m[0], matrix.m[1], matrix.m[2]}, y{matrix.m[4], matrix.m[5], matrix.m[6]},
        z{matrix.m[8], matrix.m[9], matrix.m[10]}, o{matrix.m[12], matrix.m[13], matrix.m[14]};
    const f32 hd = (farPlane - nearPlane) * 0.5f;
    WorldBox box;

    box.center = o + z * ((nearPlane + farPlane) * 0.5f);
    box.axes = {x * halfWidth, y * halfHeight, z * hd};
    box.oriented = true;
    box.half = {std::fabs(box.axes[0].x) + std::fabs(box.axes[1].x) + std::fabs(box.axes[2].x),
                std::fabs(box.axes[0].y) + std::fabs(box.axes[1].y) + std::fabs(box.axes[2].y),
                std::fabs(box.axes[0].z) + std::fabs(box.axes[1].z) + std::fabs(box.axes[2].z)};

    return box;
}

}  // namespace LyN::K3D
