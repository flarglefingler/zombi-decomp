#include "Math/Vectors.h"

#include <cmath>
#include <bit>
#include <cstring>

#include "Math/Matrices.h"
#include "CRuntime/Libm.h"
#include "Math/Float.h"

// Vectors (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   vec_math.cpp                       (no class of its own)
//   vec_angle.cpp                      (no class of its own)
//   Trmatrix.cpp                       (no class of its own)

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

f32 vecAngle(const Gear::Vec3& a, const Gear::Vec3& b, const Gear::Vec3& axis) {
    // 0xB67030. a × b through SHUFPS 0xC9: (a·b.yzx − b·a.yzx).yzx, then times the axis
    const f32 cx = a.y * b.z - b.y * a.z;
    const f32 cy = a.z * b.x - b.z * a.x;
    const f32 cz = a.x * b.y - b.x * a.y;
    const f32 tx = cx * axis.x, ty = cy * axis.y, tz = cz * axis.z;

    // The four horizontal sums, each (x + y) + z
    const f32 triple = (tx + ty) + tz;
    const f32 dot = (a.x * b.x + a.y * b.y) + a.z * b.z;
    const f32 aa = (a.x * a.x + a.y * a.y) + a.z * a.z;
    const f32 bb = (b.x * b.x + b.y * b.y) + b.z * b.z;
    const f32 n = aa * bb;
    const f32 r = rsqrtps(n);
    const f32 u = r * dot;
    f32 c = u + (0.5f - (r * r) * (0.5f * n)) * u;

    c = c < 1.0f ? c : 1.0f;    // MINPS
    c = c > -1.0f ? c : -1.0f;  // MAXPS
    const f32 x = std::fabs(c);
    const f32 p = acosPoly(x);
    const f32 s = sqrtOneMinus(x);
    const f32 pi = std::bit_cast<f32>(0x40490FDBu);
    const f32 theta = std::signbit(c) ? pi - s * p : p * s;  // PSRAD 31 picks

    // XORPS with the triple product's sign bit
    return std::bit_cast<f32>(std::bit_cast<u32>(theta) ^ (std::bit_cast<u32>(triple) & 0x80000000u));
}

f32 vecSignedAngle(const Gear::Vec3& a, const Gear::Vec3& b, const Gear::Vec3& axis) {
    // 0xB6BCD0
    const f32 aa = (a.x * a.x + a.y * a.y) + a.z * a.z;
    const f32 bb = (b.x * b.x + b.y * b.y) + b.z * b.z;
    const f32 p = aa * bb;
    const f32 dot = (a.y * b.y + a.x * b.x) + a.z * b.z;
    const f32 sq = std::sqrt(p);

    // COMISS: a NaN takes the "less" branch
    const f32 c0 = !(-p >= 0.0f) ? dot / sq : 0.0f;
    const f32 lo = !(c0 - -1.0f >= 0.0f) ? -1.0f : c0;
    const f32 c = !(1.0f - c0 >= 0.0f) ? 1.0f : lo;
    const Gear::Vec3 cr = {a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
    const f32 s = (cr.x * axis.x + cr.y * axis.y) + cr.z * axis.z;
    const f32 angle = LyN::CRuntime::libm_sse2_acosf(c);

    return !(s >= 0.0f) ? -angle : angle;
}

// Built with -ffp-contract=off (CMakeLists.txt): every product and sum is rounded on its own, like
// the exe's SSE code.
using Gear::Vec3;

TrMatrix TrMatrix::fromMat4(const Gear::Mat4& a) {
    TrMatrix t;
    bool scaled = false;
    for (int i = 0; i < 3; i++) {
        Vec3 axis{a.at(0, i), a.at(1, i), a.at(2, i)};
        t.m[4 * i] = axis.x;
        t.m[4 * i + 1] = axis.y;
        t.m[4 * i + 2] = axis.z;
        t.m[4 * i + 3] = 0;
        const f32 len = std::sqrt(LyN::Math::lengthSq(axis));
        if (std::fabs(len - 1.0f) > 1e-5f) scaled = true;
        const Vec3 unit = len > 0 ? axis * (1.0f / len) : axis;
        t.r[4 * i] = unit.x;
        t.r[4 * i + 1] = unit.y;
        t.r[4 * i + 2] = unit.z;
        t.r[4 * i + 3] = 0;
    }

    t.m[12] = t.m[13] = t.m[14] = 0;
    t.m[15] = 1;
    t.r[12] = t.r[13] = t.r[14] = 0;
    t.r[15] = 1;
    if (!scaled) std::memcpy(t.m, t.r, sizeof(t.m));
    t.t = {a.at(0, 3), a.at(1, 3), a.at(2, 3)};
    t.flags = scaled ? 1u : 0u;

    return t;
}

Gear::Mat4 TrMatrix::toMat4() const {
    Gear::Mat4 o;
    for (int i = 0; i < 3; i++)
        for (int c = 0; c < 3; c++) o.at(c, i) = m[4 * i + c];
    o.at(0, 3) = t.x;
    o.at(1, 3) = t.y;
    o.at(2, 3) = t.z;

    return o;
}

Vec3 mulVector(const TrMatrix& a, Vec3 v) {
    const f32* m = a.m;
    return {(m[0] * v.x + m[4] * v.y) + m[8] * v.z, (m[1] * v.x + m[5] * v.y) + m[9] * v.z,
            (m[2] * v.x + m[6] * v.y) + m[10] * v.z};
}

Vec3 mulPoint(const TrMatrix& a, Vec3 p) {
    const Vec3 v = mulVector(a, p);
    return {v.x + a.t.x, v.y + a.t.y, v.z + a.t.z};
}

TrMatrix invert(const TrMatrix& in) {
    TrMatrix o;
    const f32* r = in.r;

    // The rotation, transposed
    o.r[0] = r[0];
    o.r[5] = r[5];
    o.r[10] = r[10];
    o.r[1] = r[4];
    o.r[2] = r[8];
    o.r[4] = r[1];
    o.r[9] = r[6];
    o.r[6] = r[9];
    o.r[8] = r[2];
    o.r[3] = o.r[7] = o.r[11] = 0;
    o.r[12] = o.r[13] = o.r[14] = 0;
    o.r[15] = 1;
    o.flags = in.flags;
    if (!(in.flags & 1)) {
        std::memcpy(o.m, o.r, sizeof(o.m));  // 0x476350
    } else {
        const f32* m = in.m;
        f32 c01 = m[6] * m[8] - m[4] * m[10];
        f32 c00 = m[5] * m[10] - m[9] * m[6];
        f32 c02 = m[9] * m[4] - m[5] * m[8];
        const f32 det = (m[0] * c00 + m[1] * c01) + m[2] * c02;
        f32 o0, o1, o2, o4, o5, o6, o8, o9, o10;

        if (det == 0) {
            o0 = 1, o1 = 0, o2 = 0, o4 = 0, o5 = 1, o6 = 0, o8 = 0, o9 = 0, o10 = 1;
        } else {
            const f32 inv = 1.0f / det;
            o0 = c00 * inv;
            o4 = c01 * inv;
            o8 = c02 * inv;
            o2 = (m[1] * m[6] - m[2] * m[5]) * inv;
            o5 = (m[0] * m[10] - m[2] * m[8]) * inv;
            o6 = (m[2] * m[4] - m[0] * m[6]) * inv;
            o9 = (m[1] * m[8] - m[0] * m[9]) * inv;
            o10 = (m[0] * m[5] - m[1] * m[4]) * inv;
            o1 = (m[2] * m[9] - m[1] * m[10]) * inv;
        }

        o.m[0] = o0, o.m[1] = o1, o.m[2] = o2;
        o.m[4] = o4, o.m[5] = o5, o.m[6] = o6;
        o.m[8] = o8, o.m[9] = o9, o.m[10] = o10;
        o.m[3] = o.m[7] = o.m[11] = 0;
        o.m[12] = o.m[13] = o.m[14] = 0;
        o.m[15] = 1;
    }

    o.t = mulVector(o, {-in.t.x, -in.t.y, -in.t.z});
    return o;
}

Vec3 scaleOf(const TrMatrix& a) {
    if (!a.scaled()) return {1, 1, 1};

    // [I] 0xB637A0 builds the scale matrix from the scaled and unscaled blocks; its diagonal is
    // each scaled axis measured along its unit axis. The exact operation order isn't mirrored
    // (only scaled COBs and DYNs use it; see docs/formats/physics.md).
    return {LyN::Math::dot(a.axis(0), {a.r[0], a.r[1], a.r[2]}), LyN::Math::dot(a.axis(1), {a.r[4], a.r[5], a.r[6]}),
            LyN::Math::dot(a.axis(2), {a.r[8], a.r[9], a.r[10]})};
}

bool uniformScale(const TrMatrix& a) {
    if (!a.scaled()) return true;

    // [I] 0xB649C0 tests the scale matrix's off-diagonal terms and diagonal differences against 1e-7;
    // with scaleOf's diagonal only the differences are tested here.
    const Vec3 s = scaleOf(a);
    return std::fabs(s.x - s.y) <= 1e-7f && std::fabs(s.y - s.z) <= 1e-7f;
}

void dropScale(TrMatrix& a) {
    if (!(a.flags & 1)) return;
    a.flags &= ~1u;
    std::memcpy(a.m, a.r, sizeof(a.m));
}

f32 lengthSq(Vec3 v) { return (v.x * v.x + v.y * v.y) + v.z * v.z; }

Vec3 normalized(Vec3 v) {
    const f32 len = std::sqrt(LyN::Math::lengthSq(v));
    if (len != 0) {
        const f32 inv = 1.0f / len;
        return {v.x * inv, v.y * inv, v.z * inv};
    }

    return {0, 0, 0};
}

Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

f32 dot(Vec3 a, Vec3 b) { return (a.x * b.x + a.y * b.y) + a.z * b.z; }

bool isZero(Vec3 v) {
    u32 x, y, z;
    std::memcpy(&x, &v.x, 4);
    std::memcpy(&y, &v.y, 4);
    std::memcpy(&z, &v.z, 4);

    return ((x | y | z) & 0x7FFFFFFFu) == 0;
}

bool isNearZero(Vec3 v, f32 eps) { return std::fabs(v.x) <= eps && std::fabs(v.y) <= eps && std::fabs(v.z) <= eps; }

bool isNear(Vec3 a, Vec3 b, f32 eps) {
    return std::fabs(a.x - b.x) <= eps && std::fabs(a.y - b.y) <= eps && std::fabs(a.z - b.z) <= eps;
}

f32 distance(Vec3 a, Vec3 b) {
    const f32 dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt((dy * dy + dx * dx) + dz * dz);
}

}  // namespace LyN::Math
