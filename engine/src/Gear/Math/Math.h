#pragma once

#include <cmath>

#include "Gear/Types.h"

// Math: the small header-only vector and matrix maths that the whole engine shares (the exe's own routines are in
// LyN::Math, not here). Vec2 and Vec3 are plain float vectors with the few operators and free functions the callers
// need (dot, cross, length, normalize). Mat4 is a 4x4 float matrix with the usual constructors (identity,
// fromRowAxes, lookAt, perspective), the product, transformPoint and a general inverse by cofactors. Everything is
// inline and is compiled into every unit that includes it, with and without -ffp-contract=off: the expressions keep
// their exact shape.
// Was: math.h.
//
// Minimal math. Matrices are column-major with column vectors (M * v), which is what
// Metal expects. Game data stores transforms as rows = local axes (row-vector convention);
// Mat4::fromRowAxes converts.
namespace Gear {

// A 2D float vector.
struct Vec2 {
    f32 x = 0, y = 0;
};

// A 3D float vector: a position, a direction or a scale.
struct Vec3 {
    f32 x = 0, y = 0, z = 0;

    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(f32 s) const { return {x * s, y * s, z * s}; }
    Vec3& operator+=(Vec3 o) {
        x += o.x;
        y += o.y;
        z += o.z;
        return *this;
    }
};

// The dot product, a.x * b.x + a.y * b.y + a.z * b.z.
inline f32 dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
// The cross product a x b (right-handed).
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
// The length, sqrt(dot(v, v)).
inline f32 length(Vec3 v) { return std::sqrt(dot(v, v)); }
// The vector scaled to length 1; a vector of length 0 (or NaN) is returned as it is.
inline Vec3 normalize(Vec3 v) {
    f32 l = length(v);
    return l > 0 ? v * (1.0f / l) : v;
}

// A 4x4 float matrix, column-major (m[col * 4 + row]); the default is the identity.
struct Mat4 {
    f32 m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // m[col * 4 + row]

    // The element at (row, col).
    f32& at(int row, int col) { return m[col * 4 + row]; }
    f32 at(int row, int col) const { return m[col * 4 + row]; }

    // The identity matrix.
    static Mat4 identity() { return {}; }

    // rows[0..2] are the local X/Y/Z axes (including scale) as stored in the game's
    // transform block (_data.getTransform()); translation is the object's position.
    static Mat4 fromRowAxes(const f32 rows[16], Vec3 translation) {
        Mat4 r;
        for (int axis = 0; axis < 3; axis++) {
            for (int c = 0; c < 3; c++) {
                r.m[axis * 4 + c] = rows[axis * 4 + c];
            }

            r.m[axis * 4 + 3] = 0;
        }

        r.m[12] = translation.x;
        r.m[13] = translation.y;
        r.m[14] = translation.z;
        r.m[15] = 1;

        return r;
    }

    // The matrix product this * b (the column-vector convention: b is applied first).
    Mat4 operator*(const Mat4& b) const {
        Mat4 r;
        for (int c = 0; c < 4; c++) {
            for (int row = 0; row < 4; row++) {
                f32 s = 0;
                for (int k = 0; k < 4; k++) s += at(row, k) * b.at(k, c);
                r.at(row, c) = s;
            }
        }

        return r;
    }

    Mat4 inverse() const;  // general 4x4 inverse (cofactors); identity if singular

    // The point transformed by the matrix (w taken as 1, no divide).
    Vec3 transformPoint(Vec3 p) const {
        return {at(0, 0) * p.x + at(0, 1) * p.y + at(0, 2) * p.z + at(0, 3),
                at(1, 0) * p.x + at(1, 1) * p.y + at(1, 2) * p.z + at(1, 3),
                at(2, 0) * p.x + at(2, 1) * p.y + at(2, 2) * p.z + at(2, 3)};
    }

    // Right-handed view looking from eye toward target.
    static Mat4 lookAt(Vec3 eye, Vec3 target, Vec3 up) {
        Vec3 f = normalize(target - eye);
        Vec3 s = normalize(cross(f, up));
        Vec3 u = cross(s, f);
        Mat4 r;

        r.at(0, 0) = s.x;
        r.at(0, 1) = s.y;
        r.at(0, 2) = s.z;
        r.at(0, 3) = -dot(s, eye);
        r.at(1, 0) = u.x;
        r.at(1, 1) = u.y;
        r.at(1, 2) = u.z;
        r.at(1, 3) = -dot(u, eye);
        r.at(2, 0) = -f.x;
        r.at(2, 1) = -f.y;
        r.at(2, 2) = -f.z;
        r.at(2, 3) = dot(f, eye);

        return r;
    }

    // Right-handed perspective, depth mapped to [0, 1] as Metal expects.
    static Mat4 perspective(f32 fovY, f32 aspect, f32 zNear, f32 zFar) {
        f32 f = 1.0f / std::tan(fovY * 0.5f);
        Mat4 r;
        r.m[0] = f / aspect;
        r.m[5] = f;
        r.at(2, 2) = zFar / (zNear - zFar);
        r.at(2, 3) = zNear * zFar / (zNear - zFar);
        r.at(3, 2) = -1;
        r.at(3, 3) = 0;

        return r;
    }
};

// The general 4x4 inverse by cofactors: each inv[] entry is one cofactor, then every entry is divided by the
// determinant (a determinant of exactly 0 returns the identity).
inline Mat4 Mat4::inverse() const {
    const f32* a = m;
    f32 inv[16];
    inv[0] = a[5] * a[10] * a[15] - a[5] * a[11] * a[14] - a[9] * a[6] * a[15] + a[9] * a[7] * a[14] +
             a[13] * a[6] * a[11] - a[13] * a[7] * a[10];
    inv[4] = -a[4] * a[10] * a[15] + a[4] * a[11] * a[14] + a[8] * a[6] * a[15] - a[8] * a[7] * a[14] -
             a[12] * a[6] * a[11] + a[12] * a[7] * a[10];
    inv[8] = a[4] * a[9] * a[15] - a[4] * a[11] * a[13] - a[8] * a[5] * a[15] + a[8] * a[7] * a[13] +
             a[12] * a[5] * a[11] - a[12] * a[7] * a[9];
    inv[12] = -a[4] * a[9] * a[14] + a[4] * a[10] * a[13] + a[8] * a[5] * a[14] - a[8] * a[6] * a[13] -
              a[12] * a[5] * a[10] + a[12] * a[6] * a[9];
    inv[1] = -a[1] * a[10] * a[15] + a[1] * a[11] * a[14] + a[9] * a[2] * a[15] - a[9] * a[3] * a[14] -
             a[13] * a[2] * a[11] + a[13] * a[3] * a[10];
    inv[5] = a[0] * a[10] * a[15] - a[0] * a[11] * a[14] - a[8] * a[2] * a[15] + a[8] * a[3] * a[14] +
             a[12] * a[2] * a[11] - a[12] * a[3] * a[10];
    inv[9] = -a[0] * a[9] * a[15] + a[0] * a[11] * a[13] + a[8] * a[1] * a[15] - a[8] * a[3] * a[13] -
             a[12] * a[1] * a[11] + a[12] * a[3] * a[9];
    inv[13] = a[0] * a[9] * a[14] - a[0] * a[10] * a[13] - a[8] * a[1] * a[14] + a[8] * a[2] * a[13] +
              a[12] * a[1] * a[10] - a[12] * a[2] * a[9];

    inv[2] = a[1] * a[6] * a[15] - a[1] * a[7] * a[14] - a[5] * a[2] * a[15] + a[5] * a[3] * a[14] +
             a[13] * a[2] * a[7] - a[13] * a[3] * a[6];
    inv[6] = -a[0] * a[6] * a[15] + a[0] * a[7] * a[14] + a[4] * a[2] * a[15] - a[4] * a[3] * a[14] -
             a[12] * a[2] * a[7] + a[12] * a[3] * a[6];
    inv[10] = a[0] * a[5] * a[15] - a[0] * a[7] * a[13] - a[4] * a[1] * a[15] + a[4] * a[3] * a[13] +
              a[12] * a[1] * a[7] - a[12] * a[3] * a[5];
    inv[14] = -a[0] * a[5] * a[14] + a[0] * a[6] * a[13] + a[4] * a[1] * a[14] - a[4] * a[2] * a[13] -
              a[12] * a[1] * a[6] + a[12] * a[2] * a[5];
    inv[3] = -a[1] * a[6] * a[11] + a[1] * a[7] * a[10] + a[5] * a[2] * a[11] - a[5] * a[3] * a[10] -
             a[9] * a[2] * a[7] + a[9] * a[3] * a[6];
    inv[7] = a[0] * a[6] * a[11] - a[0] * a[7] * a[10] - a[4] * a[2] * a[11] + a[4] * a[3] * a[10] +
             a[8] * a[2] * a[7] - a[8] * a[3] * a[6];
    inv[11] = -a[0] * a[5] * a[11] + a[0] * a[7] * a[9] + a[4] * a[1] * a[11] - a[4] * a[3] * a[9] -
              a[8] * a[1] * a[7] + a[8] * a[3] * a[5];
    inv[15] = a[0] * a[5] * a[10] - a[0] * a[6] * a[9] - a[4] * a[1] * a[10] + a[4] * a[2] * a[9] + a[8] * a[1] * a[6] -
              a[8] * a[2] * a[5];
    f32 det = a[0] * inv[0] + a[1] * inv[4] + a[2] * inv[8] + a[3] * inv[12];
    Mat4 r;
    if (det == 0) return r;
    for (int i = 0; i < 16; i++) r.m[i] = inv[i] / det;

    return r;
}

}  // namespace Gear
