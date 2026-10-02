#include "mot/collision/overlap_tests.h"

#include <cmath>

#include "mot/shapes/shape.h"
#include "mot/shapes/shape_capsule.h"
#include "mot/shapes/shape_sphere.h"

namespace mot {

namespace {

// 0x925EF0 (the sphere pair's vt+4): the centres' squared distance, (y² + x²) + z², at most the
// radii's sum squared (B's radius first)
bool sphereSphere(const CollisionPair& p) {
    const auto& a = static_cast<const ShapeSphere&>(*p.shapeA);
    const auto& b = static_cast<const ShapeSphere&>(*p.shapeB);
    const f32 r = b.radius + a.radius;
    const f32 dx = p.frameA.t.x - p.frameB.t.x, dy = p.frameA.t.y - p.frameB.t.y, dz = p.frameA.t.z - p.frameB.t.z;
    return (dy * dy + dx * dx) + dz * dz <= r * r;
}

// 0x926970 (from 0x926B10, the sphere–capsule pair's vt+4, the frames' w lanes masked): the
// sphere's centre in the capsule's frame (each row's ((r.y·d.y + r.x·d.x) + r.z·d.z)), its height
// along the axis beyond the half length (MAXPS with 0), then (h² + x²) + z² against the radii's sum
// squared
bool sphereCapsule(const ShapeSphere& s, const Frame& fs, const ShapeCapsule& c, const Frame& fc) {
    const f32 dx = fs.t.x - fc.t.x, dy = fs.t.y - fc.t.y, dz = fs.t.z - fc.t.z;
    const f32 x = (fc.r0.y * dy + fc.r0.x * dx) + fc.r0.z * dz;
    const f32 y = (fc.r1.y * dy + fc.r1.x * dx) + fc.r1.z * dz;
    const f32 z = (fc.r2.y * dy + fc.r2.x * dx) + fc.r2.z * dz;
    const f32 h0 = std::fabs(y) - c.halfLength;
    const f32 h = h0 > 0.0f ? h0 : 0.0f;  // MAXPS(h0, 0): 0 for a NaN
    const f32 r = s.radius + c.radius;
    return (h * h + x * x) + z * z <= r * r;
}

// 0x92E0A0 (from 0x92E470, the capsule pair's vt+4, the frames' w lanes masked): the closest points
// of the two core segments (each P − u to P + u, u = halfLength × the frame's Y row), clamped to
// them as Eberly's, and their squared distance, (y² + x²) + z², against the radii's sum squared
bool capsuleCapsule(const ShapeCapsule& ca, const Frame& fa, const ShapeCapsule& cb, const Frame& fb) {
    const f32 ha = ca.halfLength;
    const f32 uax = ha * fa.r1.x, uay = ha * fa.r1.y, uaz = ha * fa.r1.z;
    const f32 d1x = uax * 2.0f, d1y = uay * 2.0f, d1z = uaz * 2.0f;
    const f32 hb = cb.halfLength;
    const f32 ubx = hb * fb.r1.x, uby = hb * fb.r1.y, ubz = hb * fb.r1.z;
    const f32 d2x = ubx * 2.0f, d2y = uby * 2.0f, d2z = ubz * 2.0f;
    // r = (P1 − uA) − (P2 − uB)
    const f32 rx = (fa.t.x - uax) - (fb.t.x - ubx);
    const f32 ry = (fa.t.y - uay) - (fb.t.y - uby);
    const f32 rz = (fa.t.z - uaz) - (fb.t.z - ubz);
    const f32 a = (d1y * d1y + d1x * d1x) + d1z * d1z;
    const f32 b = (d1y * d2y + d1x * d2x) + d1z * d2z;
    const f32 e = (d2y * d2y + d2x * d2x) + d2z * d2z;
    const f32 c = (d1y * ry + d1x * rx) + d1z * rz;
    const f32 f = (ry * d2y + rx * d2x) + rz * d2z;
    f32 denom = a * e - b * b;
    f32 sN, sD, tN, tD;
    if (std::fabs(denom) <= a * 1e-05f) {
        // Parallel: s 0, t from f / e
        sN = 0.0f;
        sD = e;
        tN = f;
        tD = e;
    } else {
        sN = f * b - c * e;
        tN = a * f - c * b;
        sD = denom;
        tD = denom;
        if (sN < 0.0f) {
            sN = 0.0f;
            tN = f;
            tD = e;
        } else if (denom < sN) {
            sN = denom;
            tN = f + b;
            tD = e;
        }
    }
    f32 sc = 0.0f, tc = 0.0f;
    if (tN < 0.0f) {
        tc = 0.0f;
        const f32 n = -c;
        if (!(n < 0.0f)) sc = a < n ? 1.0f : n / a;
    } else if (tD < tN) {
        tc = 1.0f;
        const f32 n = -c + b;
        if (!(n < 0.0f)) sc = a < n ? 1.0f : n / a;
    } else {
        sc = sN / sD;
        tc = tN / tD;
    }
    const f32 px = (sc * d1x + rx) - tc * d2x;
    const f32 py = (sc * d1y + ry) - tc * d2y;
    const f32 pz = (sc * d1z + rz) - tc * d2z;
    const f32 r = ca.radius + cb.radius;
    return (py * py + px * px) + pz * pz <= r * r;
}

}  // namespace

bool overlapShapes(const CollisionPair& p) {
    // 0x88C150's table entry, then its vt+4
    const u32 ta = p.shapeA->type() & 0x7FFF, tb = p.shapeB->type() & 0x7FFF;
    if (ta == 2 && tb == 2) return sphereSphere(p);
    if (ta == 2 && tb == 4)
        return sphereCapsule(static_cast<const ShapeSphere&>(*p.shapeA), p.frameA,
                             static_cast<const ShapeCapsule&>(*p.shapeB), p.frameB);
    if (ta == 4 && tb == 2)  // 0x907C00: the pair swapped into 0x926B10
        return sphereCapsule(static_cast<const ShapeSphere&>(*p.shapeB), p.frameB,
                             static_cast<const ShapeCapsule&>(*p.shapeA), p.frameA);
    if (ta == 4 && tb == 4)
        return capsuleCapsule(static_cast<const ShapeCapsule&>(*p.shapeA), p.frameA,
                              static_cast<const ShapeCapsule&>(*p.shapeB), p.frameB);
    return false;  // [I] not decoded (overlap_tests.h)
}

}  // namespace mot
