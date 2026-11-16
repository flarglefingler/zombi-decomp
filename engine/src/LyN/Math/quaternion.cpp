#include "Math/quaternion.h"

#include <algorithm>
#include <cmath>

namespace LyN::Math {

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

}  // namespace LyN::Math
