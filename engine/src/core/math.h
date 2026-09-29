#pragma once

#include <cmath>

#include "core/types.h"

// Minimal math. Matrices are column-major with column vectors (M * v), which is what
// Metal expects. Game data stores transforms as rows = local axes (row-vector convention);
// Mat4::fromRowAxes converts.
namespace core {

struct Vec2 {
    f32 x = 0, y = 0;
};

struct Vec3 {
    f32 x = 0, y = 0, z = 0;

    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(f32 s) const { return {x * s, y * s, z * s}; }
    Vec3& operator+=(Vec3 o) { x += o.x; y += o.y; z += o.z; return *this; }
};

inline f32 dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline f32 length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(Vec3 v) {
    f32 l = length(v);
    return l > 0 ? v * (1.0f / l) : v;
}

struct Mat4 {
    f32 m[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};  // m[col * 4 + row]

    f32& at(int row, int col) { return m[col * 4 + row]; }
    f32 at(int row, int col) const { return m[col * 4 + row]; }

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
        r.at(0, 0) = s.x; r.at(0, 1) = s.y; r.at(0, 2) = s.z; r.at(0, 3) = -dot(s, eye);
        r.at(1, 0) = u.x; r.at(1, 1) = u.y; r.at(1, 2) = u.z; r.at(1, 3) = -dot(u, eye);
        r.at(2, 0) = -f.x; r.at(2, 1) = -f.y; r.at(2, 2) = -f.z; r.at(2, 3) = dot(f, eye);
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

}  // namespace core
