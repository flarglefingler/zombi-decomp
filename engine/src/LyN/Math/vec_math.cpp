#include "Math/vec_math.h"

#include <cmath>

#include "Math/matrix.h"
#include "Math/vec_angle.h"

namespace LyN::Math {

i64 MTH_VecNullEpsilon(const Gear::Vec3* v) {
    if (!v) return 0;
    const f32 e = 0.0001f;
    return std::fabs(v->x) <= e && std::fabs(v->y) <= e && std::fabs(v->z) <= e ? 1 : 0;
}

f32 MTH_VecNorm(Gear::Vec3* v) {
#pragma clang fp contract(off)
    if (!v) return 0.0f;
    const f32 x = v->x * v->x, y = v->y * v->y, z = v->z * v->z;
    return std::sqrt((x + y) + z);
}

f32 MTH_VecDistance(Gear::Vec3* a, Gear::Vec3* b) {
#pragma clang fp contract(off)
    Gear::Vec3 d{a->x - b->x, a->y - b->y, a->z - b->z};
    return MTH_VecNorm(&d);
}

namespace {

// 0x498CB0: every component's magnitude at most eps
bool nullWithin(const Gear::Vec3& v, f32 eps) {
    return std::fabs(v.x) <= eps && std::fabs(v.y) <= eps && std::fabs(v.z) <= eps;
}

// 0x478EA0: (x·x + y·y) + z·z
f32 squaredLength(const Gear::Vec3& v) {
#pragma clang fp contract(off)
    return (v.x * v.x + v.y * v.y) + v.z * v.z;
}

}  // namespace

Gear::Vec3 vecBlendRotate(const Gear::Vec3& a, const Gear::Vec3& b, f32 t, bool clamp) {
    // 0xB6BE70
#pragma clang fp contract(off)
    if (clamp) {
        if (0.0f > t) t = 0.0f;  // COMISS: a NaN keeps it
        if (t > 1.0f) t = 1.0f;
    }

    Gear::Vec3 out{};
    bool done = false;
    if (nullWithin(a, 1e-07f)) {
        done = true;
        out = b;
    }

    if (nullWithin(b, 1e-07f)) {
        done = true;
        out = a;
    }

    if (!done) {
        // 0x4CF210 (on a): a × b
        Gear::Vec3 axis{a.y * b.z - a.z * b.y, b.x * a.z - a.x * b.z, a.x * b.y - b.x * a.y};
        if (nullWithin(axis, 1e-05f)) {
            if ((a.x * b.x + a.y * b.y) + a.z * b.z > 0.0f) {
                out = a;
                done = true;
            } else {
                axis = {0.0f, a.z, -a.y};
                if (nullWithin(axis, 0.001f)) axis = {-a.z, 0.0f, a.x};
            }
        }

        if (!done) {
            // 0x498C00: normalised in place, zero for a zero length
            const f32 len = std::sqrt((axis.x * axis.x + axis.y * axis.y) + axis.z * axis.z);
            if (len != 0.0f) {
                const f32 k = 1.0f / len;
                axis = {k * axis.x, k * axis.y, k * axis.z};
            } else {
                axis = {};
            }

            const f32 angle = vecSignedAngle(a, b, axis) * t;     // 0xB6BCD0
            const Gear::Mat4 r = rotationFromAxisAngle(axis, angle);  // 0xB62C90
            const f32* m = r.m;

            // 0x479230: a through the rotation's rows
            out = {(m[4] * a.y + a.x * m[0]) + m[8] * a.z, (m[1] * a.x + m[5] * a.y) + m[9] * a.z,
                   (m[2] * a.x + m[6] * a.y) + m[10] * a.z};
        }
    }

    const f32 la = std::sqrt(squaredLength(a));  // (sqrtss of 0x478EA0's)
    const f32 lb = std::sqrt(squaredLength(b));
    if (nullWithin(out, 1e-07f)) return {};
    f32 u = !(t - 0.0f >= 0.0f) ? 0.0f : t;  // COMISS, JB: a NaN gives 0
    u = !(1.0f - t >= 0.0f) ? 1.0f : u;

    // 0x498B70: (x·k, k·y, z·k), k = 1/√((x² + y²) + z²); zero for a zero length
    const f32 n = std::sqrt((out.x * out.x + out.y * out.y) + out.z * out.z);
    if (n == 0.0f) {
        out = {};
    } else {
        const f32 k = 1.0f / n;
        out = {out.x * k, k * out.y, out.z * k};
    }

    const f32 s = (lb - la) * u + la;
    return {out.x * s, out.y * s, out.z * s};  // 0x47ECD0
}

void MTH_VecBlendRotate(const Gear::Vec3* from, const Gear::Vec3* to, f32 t, Gear::Vec3* out) {
    // 0x652DE0 -> 0xB6C220(out, from, to, t, 1)
    if (!from || !to || !out) return;
    *out = vecBlendRotate(*from, *to, t, true);
}

}  // namespace LyN::Math
