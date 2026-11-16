#include "MotionLibrary/Collision/overlap_tests.h"

#include <cmath>

#include "MotionLibrary/Collision/Mpr.h"
#include "MotionLibrary/Collision/overlap_mesh_box.h"
#include "MotionLibrary/Collision/overlap_mesh_sphere.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

namespace LyN::MotionLibrary {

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

// 0x926450 (from 0x9265D0, the sphere–box pair's vt+4, the frames' w lanes masked): the sphere's
// centre in the box's frame (each row's (r.y·d.y + r.x·d.x) + r.z·d.z), each component's distance
// beyond the half extent (MAXPS with 0), its length squared (y² + x²) + z² against the radius squared
bool sphereBox(const ShapeSphere& s, const Frame& fs, const ShapeBox& b, const Frame& fb) {
    const Frame f = masked(fb);
    const V4 local = rowDots(f.rotation(), masked(fs).t - f.t);
    const V4 q = max4(abs4(local) - V4::from(b.halfExtents), V4{});

    return dot3(q, q) <= s.radius * s.radius;
}

// 0x92A050 (the box pair's vt+4, the frames' w lanes masked): the separating axes of two boxes
// (Gottschalk's fifteen) with 1e−5 added to the rotation's magnitudes (0xCB37B0, w 0): B in A's
// frame, R = A's rows · B's (each (y + x) + z), t = (B.t − A.t) in A's frame (rowDots); A's three
// axes, B's three, then A's axes × B's three at a time
bool boxBox(const ShapeBox& ba, const Frame& fa0, const ShapeBox& bb, const Frame& fb0) {
    const Frame a = masked(fa0), b = masked(fb0);
    const V4 ha = V4::from(ba.halfExtents), hb = V4::from(bb.halfExtents);
    auto row = [&](V4 ai) { return V4{dot3(b.r0, ai), dot3(b.r1, ai), dot3(b.r2, ai), 0}; };
    const V4 r0 = row(a.r0), r1 = row(a.r1), r2 = row(a.r2);
    const V4 t = rowDots(a.rotation(), b.t - a.t);
    const V4 eps{1e-5f, 1e-5f, 1e-5f, 0};
    const V4 q0 = abs4(r0) + eps, q1 = abs4(r1) + eps, q2 = abs4(r2) + eps;

    auto within = [](V4 v, V4 r) {
        const V4 m = abs4(v);
        return m.x <= r.x && m.y <= r.y && m.z <= r.z && m.w <= r.w;
    };

    // A's axes
    if (!within(t, rowDots({q0, q1, q2}, hb) + ha)) return false;

    // B's axes
    const V4 tb = t.zzzz() * r2 + (t.yyyy() * r1 + t.xxxx() * r0);
    if (!within(tb, (ha.zzzz() * q2 + (ha.yyyy() * q1 + ha.xxxx() * q0)) + hb)) return false;

    // A's axes × B's (|R|'s rows against B's half extents turned: 0x9122C0's sum for the last)
    auto across = [&](V4 q) { return q.yzx() * hb.zxy() + q.zxy() * hb.yzx(); };
    if (!within(t.zzzz() * r1 - t.yyyy() * r2, (ha.yyyy() * q2 + ha.zzzz() * q1) + across(q0))) return false;
    if (!within(t.xxxx() * r2 - t.zzzz() * r0, (ha.xxxx() * q2 + ha.zzzz() * q0) + across(q1))) return false;

    return within(t.yyyy() * r0 - t.xxxx() * r1, (ha.xxxx() * q1 + ha.yyyy() * q0) + across(q2));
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
    if (ta == 2 && tb == 3)  // 0x9265D0
        return sphereBox(static_cast<const ShapeSphere&>(*p.shapeA), p.frameA, static_cast<const ShapeBox&>(*p.shapeB),
                         p.frameB);
    if (ta == 3 && tb == 2)  // 0x907AA0: the pair swapped into 0x9265D0
        return sphereBox(static_cast<const ShapeSphere&>(*p.shapeB), p.frameB, static_cast<const ShapeBox&>(*p.shapeA),
                         p.frameA);
    if (ta == 3 && tb == 3)  // 0x92A050
        return boxBox(static_cast<const ShapeBox&>(*p.shapeA), p.frameA, static_cast<const ShapeBox&>(*p.shapeB),
                      p.frameB);

    // MPR (0x91ACF0): the box–capsule pair and every pair with a hull, written for the lower type
    // first; the other order swaps the pair into it (0x906B80 for capsule–box, the hull rows'
    // likewise)
    const bool hull = (ta == 5 || tb == 5) && ta >= 2 && ta <= 5 && tb >= 2 && tb <= 5;
    if ((ta == 3 && tb == 4) || (hull && ta <= tb)) return mprOverlap(p);
    if ((ta == 4 && tb == 3) || (hull && tb < ta)) return mprOverlap(p.swapped());

    // The meshes' pairs (the zones' overlaps, vt+4): a sphere or a box with a mesh, whose triangles
    // are filtered by the materials' groups and rules (0x91C940, 0x91E730; the other order's
    // wrappers 0x907940 and 0x907520 swap the pair into them)
    constexpr u32 mesh = Shape::kTriMesh, box = Shape::kBox & 0x7FFF, sphere = Shape::kSphere & 0x7FFF;
    if (ta == mesh && tb == box) return overlapMeshBox(p, MeshOverlapFilter::pair());
    if (ta == box && tb == mesh) return overlapMeshBox(p.swapped(), MeshOverlapFilter::pair());
    if (ta == mesh && tb == sphere) return overlapMeshSphere(p, MeshOverlapFilter::pair());
    if (ta == sphere && tb == mesh) return overlapMeshSphere(p.swapped(), MeshOverlapFilter::pair());

    // [I] the capsule's and the hull's mesh pairs (0x920EA0, 0x925560's neighbours) and type 7's aren't transcribed (overlap_tests.h)
    return false;
}

bool overlapShapesQuery(const CollisionPair& p, u32 materialAny, u32 materialAll) {
    // 0x88C150's table entry, then its vt+8
    const u32 ta = p.shapeA->type() & 0x7FFF, tb = p.shapeB->type() & 0x7FFF;
    constexpr u32 mesh = Shape::kTriMesh, box = Shape::kBox & 0x7FFF, sphere = Shape::kSphere & 0x7FFF;
    const MeshOverlapFilter filter = MeshOverlapFilter::query(materialAny, materialAll);

    if (ta == mesh && tb == box) return overlapMeshBox(p, filter);                  // 0x91EE90
    if (ta == box && tb == mesh) return overlapMeshBox(p.swapped(), filter);        // 0x908860
    if (ta == mesh && tb == sphere) return overlapMeshSphere(p, filter);            // 0x91CF20
    if (ta == sphere && tb == mesh) return overlapMeshSphere(p.swapped(), filter);  // 0x908DC9's

    return overlapShapes(p);
}

}  // namespace LyN::MotionLibrary
