#include "Math/Vectors.h"

#include <bit>
#include <cmath>
#include <cstring>

#include "CRuntime/Msvcr110.h"
#include "Math/Float.h"
#include "Math/Matrices.h"

// Vectors: MTH's vector maths, in three parts, in this order.
//  - The MTH_Vec* natives (null test, norm, distance), the angular blend vecBlendRotate (0xB6BE70) and its AI
//    wrapper, then the two angle routines: vecAngle (0xB67030, MOTION's hinge drive) and vecSignedAngle (0xB6BCD0).
//  - TrMatrix (the LyN transform block, 0x90 bytes): build from a Mat4, back to a Mat4, multiply a vector or a
//    point, invert (0x4E3CC0), the scale diagonal, the uniform-scale test and dropping the scale.
//  - The small vector helpers (lengthSq 0x478EA0, normalized 0x498B70, cross 0x498B10, dot, the zero/near tests,
//    distance 0x479410).
// Built with -ffp-contract=off (CMakeLists.txt): every product and sum is rounded on its own, like the exe's SSE code,
// so every expression keeps its shape, and the in-function `#pragma clang fp contract(off)` lines stay where they are.
// Was: vec_math.cpp, vec_angle.cpp, Trmatrix.cpp (the headers vec_math.h, vec_angle.h, Trmatrix.h).
// Specified by docs/formats/physics.md and docs/formats/motion_library.md.

namespace LyN::Math {

// Built with -ffp-contract=off (CMakeLists.txt): every product and sum is rounded on its own, like
// the exe's SSE code.
using Gear::Vec3;

namespace {

// The tolerances of the null tests (the exe's constants)
constexpr f32 kVectorNullEpsilon = 0.0001f;        // MTH_VecNullEpsilon's per-component limit (0xC94B14)
constexpr f32 kNullVectorTolerance = 1e-07f;       // a vector counts as null within this (0x498CB0)
constexpr f32 kNullAxisTolerance = 1e-05f;         // the cross product counts as null within this (0x4CF210's axis)
constexpr f32 kNullFallbackTolerance = 0.001f;     // the replacement axis counts as null within this
constexpr f32 kUnitLengthTolerance = 1e-5f;        // an axis is unit length within this (TrMatrix::fromMat4)
constexpr f32 kUniformScaleTolerance = 1e-7f;      // the scale diagonal's differences (0xB649C0)

// IEEE bit patterns
constexpr u32 kSignBitMask = 0x80000000u;          // the sign bit (the triple product's, XORed into the angle)
constexpr u32 kAbsoluteValueMask = 0x7FFFFFFFu;    // everything but the sign bit (isZero: +0 and -0 alike)
constexpr u32 kPiBits = 0x40490FDBu;               // pi as a float (vecAngle's reflection for a negative cosine)

// 0x498CB0: every component's magnitude at most eps
bool nullWithin(const Vec3& v, f32 eps) {
    return std::fabs(v.x) <= eps && std::fabs(v.y) <= eps && std::fabs(v.z) <= eps;
}

// 0x478EA0: (x·x + y·y) + z·z
f32 squaredLength(const Vec3& v) {
#pragma clang fp contract(off)
    return (v.x * v.x + v.y * v.y) + v.z * v.z;
}

}  // namespace

i64 MTH_VecNullEpsilon(const Vec3* v) {
    if (!v) return 0;

    const f32 epsilon = kVectorNullEpsilon;

    return std::fabs(v->x) <= epsilon && std::fabs(v->y) <= epsilon && std::fabs(v->z) <= epsilon ? 1 : 0;
}

f32 MTH_VecNorm(Vec3* v) {
#pragma clang fp contract(off)
    if (!v) return 0.0f;

    const f32 xSquared = v->x * v->x;
    const f32 ySquared = v->y * v->y;
    const f32 zSquared = v->z * v->z;

    return std::sqrt((xSquared + ySquared) + zSquared);
}

f32 MTH_VecDistance(Vec3* a, Vec3* b) {
#pragma clang fp contract(off)
    Vec3 difference{a->x - b->x, a->y - b->y, a->z - b->z};

    return MTH_VecNorm(&difference);
}

Vec3 vecBlendRotate(const Vec3& from, const Vec3& to, f32 t, bool clamp) {
    // 0xB6BE70
#pragma clang fp contract(off)
    if (clamp) {
        if (0.0f > t) t = 0.0f;  // COMISS: a NaN keeps it
        if (t > 1.0f) t = 1.0f;
    }

    Vec3 out{};
    bool done = false;
    if (nullWithin(from, kNullVectorTolerance)) {
        done = true;
        out = to;
    }

    if (nullWithin(to, kNullVectorTolerance)) {
        done = true;
        out = from;
    }

    if (!done) {
        // 0x4CF210 (on from): from × to
        Vec3 axis{from.y * to.z - from.z * to.y, to.x * from.z - from.x * to.z, from.x * to.y - to.x * from.y};
        if (nullWithin(axis, kNullAxisTolerance)) {
            if ((from.x * to.x + from.y * to.y) + from.z * to.z > 0.0f) {
                out = from;
                done = true;
            } else {
                axis = {0.0f, from.z, -from.y};
                if (nullWithin(axis, kNullFallbackTolerance)) axis = {-from.z, 0.0f, from.x};
            }
        }

        if (!done) {
            // 0x498C00: normalised in place, zero for a zero length
            const f32 axisLength = std::sqrt((axis.x * axis.x + axis.y * axis.y) + axis.z * axis.z);
            if (axisLength != 0.0f) {
                const f32 inverseLength = 1.0f / axisLength;
                axis = {inverseLength * axis.x, inverseLength * axis.y, inverseLength * axis.z};
            } else {
                axis = {};
            }

            const f32 angle = vecSignedAngle(from, to, axis) * t;              // 0xB6BCD0
            const Gear::Mat4 rotation = rotationFromAxisAngle(axis, angle);  // 0xB62C90
            const f32* rows = rotation.m;

            // 0x479230: from through the rotation's rows
            out = {(rows[4] * from.y + from.x * rows[0]) + rows[8] * from.z,
                   (rows[1] * from.x + rows[5] * from.y) + rows[9] * from.z,
                   (rows[2] * from.x + rows[6] * from.y) + rows[10] * from.z};
        }
    }

    const f32 fromLength = std::sqrt(squaredLength(from));  // (sqrtss of 0x478EA0's)
    const f32 toLength = std::sqrt(squaredLength(to));
    if (nullWithin(out, kNullVectorTolerance)) return {};

    f32 clampedT = !(t - 0.0f >= 0.0f) ? 0.0f : t;  // COMISS, JB: a NaN gives 0
    clampedT = !(1.0f - t >= 0.0f) ? 1.0f : clampedT;

    // 0x498B70: (x·k, k·y, z·k), k = 1/√((x² + y²) + z²); zero for a zero length
    const f32 outLength = std::sqrt((out.x * out.x + out.y * out.y) + out.z * out.z);
    if (outLength == 0.0f) {
        out = {};
    } else {
        const f32 inverseLength = 1.0f / outLength;
        out = {out.x * inverseLength, inverseLength * out.y, out.z * inverseLength};
    }

    const f32 blendedLength = (toLength - fromLength) * clampedT + fromLength;

    return {out.x * blendedLength, out.y * blendedLength, out.z * blendedLength};  // 0x47ECD0
}

void MTH_VecBlendRotate(const Vec3* from, const Vec3* to, f32 t, Vec3* out) {
    // 0x652DE0 -> 0xB6C220(out, from, to, t, 1)
    if (!from || !to || !out) return;

    *out = vecBlendRotate(*from, *to, t, true);
}

f32 vecAngle(const Vec3& a, const Vec3& b, const Vec3& axis) {
    // 0xB67030. a × b through SHUFPS 0xC9: (a·b.yzx − b·a.yzx).yzx, then times the axis
    const f32 crossX = a.y * b.z - b.y * a.z;
    const f32 crossY = a.z * b.x - b.z * a.x;
    const f32 crossZ = a.x * b.y - b.x * a.y;
    const f32 tripleX = crossX * axis.x;
    const f32 tripleY = crossY * axis.y;
    const f32 tripleZ = crossZ * axis.z;

    // The four horizontal sums, each (x + y) + z
    const f32 triple = (tripleX + tripleY) + tripleZ;
    const f32 dot = (a.x * b.x + a.y * b.y) + a.z * b.z;
    const f32 aSquared = (a.x * a.x + a.y * a.y) + a.z * a.z;
    const f32 bSquared = (b.x * b.x + b.y * b.y) + b.z * b.z;
    const f32 lengthProduct = aSquared * bSquared;
    const f32 inverseRoot = rsqrtps(lengthProduct);
    const f32 scaledDot = inverseRoot * dot;
    f32 cosine = scaledDot + (0.5f - (inverseRoot * inverseRoot) * (0.5f * lengthProduct)) * scaledDot;

    cosine = cosine < 1.0f ? cosine : 1.0f;    // MINPS
    cosine = cosine > -1.0f ? cosine : -1.0f;  // MAXPS

    const f32 magnitude = std::fabs(cosine);
    const f32 polynomial = acosPoly(magnitude);
    const f32 root = sqrtOneMinus(magnitude);
    const f32 pi = std::bit_cast<f32>(kPiBits);
    const f32 theta = std::signbit(cosine) ? pi - root * polynomial : polynomial * root;  // PSRAD 31 picks

    // XORPS with the triple product's sign bit
    return std::bit_cast<f32>(std::bit_cast<u32>(theta) ^ (std::bit_cast<u32>(triple) & kSignBitMask));
}

f32 vecSignedAngle(const Vec3& a, const Vec3& b, const Vec3& axis) {
    // 0xB6BCD0
    const f32 aSquared = (a.x * a.x + a.y * a.y) + a.z * a.z;
    const f32 bSquared = (b.x * b.x + b.y * b.y) + b.z * b.z;
    const f32 lengthProduct = aSquared * bSquared;
    const f32 dot = (a.y * b.y + a.x * b.x) + a.z * b.z;
    const f32 root = std::sqrt(lengthProduct);

    // COMISS: a NaN takes the "less" branch
    const f32 rawCosine = !(-lengthProduct >= 0.0f) ? dot / root : 0.0f;
    const f32 lowClamped = !(rawCosine - -1.0f >= 0.0f) ? -1.0f : rawCosine;
    const f32 cosine = !(1.0f - rawCosine >= 0.0f) ? 1.0f : lowClamped;
    const Vec3 cross = {a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
    const f32 side = (cross.x * axis.x + cross.y * axis.y) + cross.z * axis.z;
    const f32 angle = LyN::CRuntime::libm_sse2_acosf(cosine);

    return !(side >= 0.0f) ? -angle : angle;
}

TrMatrix TrMatrix::fromMat4(const Gear::Mat4& matrix) {
    TrMatrix result;
    bool scaled = false;
    for (int i = 0; i < 3; i++) {
        Vec3 axis{matrix.at(0, i), matrix.at(1, i), matrix.at(2, i)};
        result.m[kRowStride * i] = axis.x;
        result.m[kRowStride * i + 1] = axis.y;
        result.m[kRowStride * i + 2] = axis.z;
        result.m[kRowStride * i + 3] = 0;

        const f32 length = std::sqrt(LyN::Math::lengthSq(axis));
        if (std::fabs(length - 1.0f) > kUnitLengthTolerance) scaled = true;

        const Vec3 unit = length > 0 ? axis * (1.0f / length) : axis;
        result.r[kRowStride * i] = unit.x;
        result.r[kRowStride * i + 1] = unit.y;
        result.r[kRowStride * i + 2] = unit.z;
        result.r[kRowStride * i + 3] = 0;
    }

    result.m[12] = result.m[13] = result.m[14] = 0;
    result.m[15] = 1;
    result.r[12] = result.r[13] = result.r[14] = 0;
    result.r[15] = 1;
    if (!scaled) std::memcpy(result.m, result.r, sizeof(result.m));

    result.t = {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    result.flags = scaled ? kScaledFlag : 0u;

    return result;
}

Gear::Mat4 TrMatrix::toMat4() const {
    Gear::Mat4 matrix;
    for (int i = 0; i < 3; i++) {
        for (int c = 0; c < 3; c++) matrix.at(c, i) = m[kRowStride * i + c];
    }

    matrix.at(0, 3) = t.x;
    matrix.at(1, 3) = t.y;
    matrix.at(2, 3) = t.z;

    return matrix;
}

Vec3 mulVector(const TrMatrix& transform, Vec3 v) {
    const f32* axes = transform.m;

    return {(axes[0] * v.x + axes[4] * v.y) + axes[8] * v.z, (axes[1] * v.x + axes[5] * v.y) + axes[9] * v.z,
            (axes[2] * v.x + axes[6] * v.y) + axes[10] * v.z};
}

Vec3 mulPoint(const TrMatrix& transform, Vec3 point) {
    const Vec3 rotated = mulVector(transform, point);

    return {rotated.x + transform.t.x, rotated.y + transform.t.y, rotated.z + transform.t.z};
}

TrMatrix invert(const TrMatrix& transform) {
    TrMatrix inverse;
    const f32* rotation = transform.r;

    // The rotation, transposed
    inverse.r[0] = rotation[0];
    inverse.r[5] = rotation[5];
    inverse.r[10] = rotation[10];
    inverse.r[1] = rotation[4];
    inverse.r[2] = rotation[8];
    inverse.r[4] = rotation[1];
    inverse.r[9] = rotation[6];
    inverse.r[6] = rotation[9];
    inverse.r[8] = rotation[2];
    inverse.r[3] = inverse.r[7] = inverse.r[11] = 0;
    inverse.r[12] = inverse.r[13] = inverse.r[14] = 0;
    inverse.r[15] = 1;
    inverse.flags = transform.flags;
    if (!(transform.flags & TrMatrix::kScaledFlag)) {
        std::memcpy(inverse.m, inverse.r, sizeof(inverse.m));  // 0x476350
    } else {
        const f32* axes = transform.m;
        f32 cofactor01 = axes[6] * axes[8] - axes[4] * axes[10];
        f32 cofactor00 = axes[5] * axes[10] - axes[9] * axes[6];
        f32 cofactor02 = axes[9] * axes[4] - axes[5] * axes[8];
        const f32 determinant = (axes[0] * cofactor00 + axes[1] * cofactor01) + axes[2] * cofactor02;
        f32 inverse0, inverse1, inverse2, inverse4, inverse5, inverse6, inverse8, inverse9, inverse10;

        if (determinant == 0) {
            inverse0 = 1;
            inverse1 = 0;
            inverse2 = 0;
            inverse4 = 0;
            inverse5 = 1;
            inverse6 = 0;
            inverse8 = 0;
            inverse9 = 0;
            inverse10 = 1;
        } else {
            const f32 reciprocal = 1.0f / determinant;
            inverse0 = cofactor00 * reciprocal;
            inverse4 = cofactor01 * reciprocal;
            inverse8 = cofactor02 * reciprocal;
            inverse2 = (axes[1] * axes[6] - axes[2] * axes[5]) * reciprocal;
            inverse5 = (axes[0] * axes[10] - axes[2] * axes[8]) * reciprocal;
            inverse6 = (axes[2] * axes[4] - axes[0] * axes[6]) * reciprocal;
            inverse9 = (axes[1] * axes[8] - axes[0] * axes[9]) * reciprocal;
            inverse10 = (axes[0] * axes[5] - axes[1] * axes[4]) * reciprocal;
            inverse1 = (axes[2] * axes[9] - axes[1] * axes[10]) * reciprocal;
        }

        inverse.m[0] = inverse0;
        inverse.m[1] = inverse1;
        inverse.m[2] = inverse2;
        inverse.m[4] = inverse4;
        inverse.m[5] = inverse5;
        inverse.m[6] = inverse6;
        inverse.m[8] = inverse8;
        inverse.m[9] = inverse9;
        inverse.m[10] = inverse10;
        inverse.m[3] = inverse.m[7] = inverse.m[11] = 0;
        inverse.m[12] = inverse.m[13] = inverse.m[14] = 0;
        inverse.m[15] = 1;
    }

    inverse.t = mulVector(inverse, {-transform.t.x, -transform.t.y, -transform.t.z});

    return inverse;
}

Vec3 scaleOf(const TrMatrix& transform) {
    if (!transform.scaled()) return {1, 1, 1};

    // [I] 0xB637A0 builds the scale matrix from the scaled and unscaled blocks; its diagonal is
    // each scaled axis measured along its unit axis. The exact operation order isn't mirrored
    // (only scaled COBs and DYNs use it; see docs/formats/physics.md).
    const f32* unitAxes = transform.r;

    return {LyN::Math::dot(transform.axis(0), {unitAxes[0], unitAxes[1], unitAxes[2]}),
            LyN::Math::dot(transform.axis(1), {unitAxes[4], unitAxes[5], unitAxes[6]}),
            LyN::Math::dot(transform.axis(2), {unitAxes[8], unitAxes[9], unitAxes[10]})};
}

bool uniformScale(const TrMatrix& transform) {
    if (!transform.scaled()) return true;

    // [I] 0xB649C0 tests the scale matrix's off-diagonal terms and diagonal differences against 1e-7;
    // with scaleOf's diagonal only the differences are tested here.
    const Vec3 scale = scaleOf(transform);

    return std::fabs(scale.x - scale.y) <= kUniformScaleTolerance &&
           std::fabs(scale.y - scale.z) <= kUniformScaleTolerance;
}

void dropScale(TrMatrix& transform) {
    if (!(transform.flags & TrMatrix::kScaledFlag)) return;

    transform.flags &= ~TrMatrix::kScaledFlag;
    std::memcpy(transform.m, transform.r, sizeof(transform.m));
}

f32 lengthSq(Vec3 v) { return (v.x * v.x + v.y * v.y) + v.z * v.z; }

Vec3 normalized(Vec3 v) {
    const f32 length = std::sqrt(LyN::Math::lengthSq(v));
    if (length != 0) {
        const f32 inverseLength = 1.0f / length;

        return {v.x * inverseLength, v.y * inverseLength, v.z * inverseLength};
    }

    return {0, 0, 0};
}

Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

f32 dot(Vec3 a, Vec3 b) { return (a.x * b.x + a.y * b.y) + a.z * b.z; }

bool isZero(Vec3 v) {
    u32 xBits, yBits, zBits;
    std::memcpy(&xBits, &v.x, 4);
    std::memcpy(&yBits, &v.y, 4);
    std::memcpy(&zBits, &v.z, 4);

    return ((xBits | yBits | zBits) & kAbsoluteValueMask) == 0;
}

bool isNearZero(Vec3 v, f32 eps) { return std::fabs(v.x) <= eps && std::fabs(v.y) <= eps && std::fabs(v.z) <= eps; }

bool isNear(Vec3 a, Vec3 b, f32 eps) {
    return std::fabs(a.x - b.x) <= eps && std::fabs(a.y - b.y) <= eps && std::fabs(a.z - b.z) <= eps;
}

f32 distance(Vec3 a, Vec3 b) {
    const f32 dx = a.x - b.x;
    const f32 dy = a.y - b.y;
    const f32 dz = a.z - b.z;

    return std::sqrt((dy * dy + dx * dx) + dz * dz);
}

}  // namespace LyN::Math
