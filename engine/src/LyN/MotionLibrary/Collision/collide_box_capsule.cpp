#include "MotionLibrary/Collision/collide_box_capsule.h"

#include <bit>
#include <cmath>

#include "MotionLibrary/Collision/box_polytope.h"
#include "MotionLibrary/Collision/gjk_box_segment.h"
#include "MotionLibrary/Collision/polytope_segment.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kApart = std::bit_cast<f32>(0x34000000u);     // 0xCB37A0: FLT_EPSILON
constexpr f32 kParallel = std::bit_cast<f32>(0x3F7F3B64u);  // 0xCB37F0: 0.997
constexpr u32 kConvexKey = 0xFFFF0000u;
const V4 kOne = V4::splat(1.0f);  // 0xD25210

// 0x92C690: the box's face along n: the axis whose component of n in the box's frame is the
// largest (|x| < |y| picks y unless |y| < |z|; else z when |x| < |z|), times two, plus one when
// that component is negative
u32 boxFaceAlong(const Frame& f, V4 n) {
    const V4 l = rowDots(f.rotation(), n);
    const f32 ax = std::fabs(l.x), ay = std::fabs(l.y), az = std::fabs(l.z);
    u32 axis;

    if (ax < ay)
        axis = ay < az ? 2 : 1;
    else
        axis = ax < az ? 2 : 0;
    const f32 s = axis == 0 ? l.x : axis == 1 ? l.y : l.z;

    return axis * 2 + (s < 0.0f ? 1 : 0);
}

// 0x92B9E0: that face's plane in the world: the frame's row (negated for the negative side), the
// offset t·n + the half extent
V4 boxFacePlane(const Frame& f, V4 he, u32 face) {
    const u32 axis = face / 2;
    V4 n = axis == 0 ? f.r0 : axis == 1 ? f.r1 : f.r2;
    if (face & 1) n = -n;
    const f32 h = axis == 0 ? he.x : axis == 1 ? he.y : he.z;

    return {n.x, n.y, n.z, dot3(f.t, n) + h};
}

// 0x92B650: the face's four side planes: the other two axes' rows, each negated then not, offsets
// h − r·t and r·t + h
void boxFaceSidePlanes(V4 planes[4], const Frame& f, V4 he, u32 face) {
    const u32 axis = face / 2;
    V4 ra = f.r0, rb = f.r1;
    f32 ha = he.x, hb = he.y;

    if (axis == 0) {
        ra = f.r1, ha = he.y, rb = f.r2, hb = he.z;
    } else if (axis == 1) {
        rb = f.r2, hb = he.z;
    }

    const f32 sa = dot3(ra, f.t), sb = dot3(rb, f.t);
    planes[0] = {-ra.x, -ra.y, -ra.z, ha - sa};
    planes[1] = {ra.x, ra.y, ra.z, sa + ha};
    planes[2] = {-rb.x, -rb.y, -rb.z, hb - sb};
    planes[3] = {rb.x, rb.y, rb.z, sb + hb};
}

}  // namespace

u32 collideBoxCapsule(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeA);
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeB);
    const Frame fb = masked(pair.frameA), fc = masked(pair.frameB);  // 0x92CC50
    const V4 he = V4::from(box.halfExtents);
    const V4 radius = V4::splat(capsule.radius);

    // 0x92A530: the capsule's core segment in the world, the GJK distance to the box (0x8CEF10's
    // support object, at most 16 steps)
    const V4 seg[2] = {fc.apply(V4{0.0f, -capsule.halfLength, 0.0f, 0.0f}),
                       fc.apply(V4{0.0f, capsule.halfLength, 0.0f, 0.0f})};
    const GjkResult g = gjkBoxSegment(fb, he, seg, 0x10);

    if (!(kApart < g.distance.x)) {
        // 0x92B24F: touching or crossing: the box as a polytope against the segment
        const BoxPolytope poly(box.halfExtents);
        const SegmentAxis axis = segmentAxis(fb, poly.polytope, seg[0], seg[1]);
        if (axis.type == 0) return segmentFaceContacts(out, fb, poly.polytope, seg, radius, u32(axis.a), false);
        if (axis.type == 2) return segmentEdgeContact(out, fb, poly.polytope, seg, radius, u32(axis.a), false);

        return 0;
    }

    // 0x92A6A4: apart: the normal from the box's point to the segment's, the box's face along it
    const V4 diff = g.onB - g.onA;
    const V4 n = (kOne / sqrt4(dot4(diff, diff))) * diff;
    const u32 face = boxFaceAlong(fb, n);
    const V4 plane = boxFacePlane(fb, he, face);

    if (kParallel < std::fabs(dot3(plane.masked(), n))) {
        // 0x92A75E: the normal within 0.997 of the face's: the segment clipped by the face's four
        // side planes; two points left, a contact for each within the radius of the face's plane,
        // and none otherwise, without the closest points' (known-bugs.md #100)
        V4 planes[4];
        boxFaceSidePlanes(planes, fb, he, face);
        SegmentPoint a[2] = {{seg[0].masked(), 0x80000000u | (face & 0xFFF)},
                             {seg[1].masked(), 0x81000000u | (face & 0xFFF)}};
        SegmentPoint b[2];
        u32 count = clipSegment(b, a, planes[0].masked(), planes[0].w);

        if (count == 2) count = clipSegment(a, b, planes[1].masked(), planes[1].w);
        if (count == 2) count = clipSegment(b, a, planes[2].masked(), planes[2].w);
        if (count == 2) count = clipSegment(a, b, planes[3].masked(), planes[3].w);
        if (count == 2) {  // 0x92B092
            const V4 m = plane.masked();
            u32 k = 0;
            for (const SegmentPoint& sp : a) {
                const f32 s = dot3(m, sp.p) - plane.w;
                if (!(s <= capsule.radius)) continue;
                Contact& c = out[k++];
                c.normal = m.xyz();
                c.separation = s - capsule.radius;
                c.pointA = (sp.p - V4::splat(s) * m).xyz();
                c.featureId = sp.feature;
                c.pointB = (sp.p - radius * m).xyz();
                c.key = kConvexKey;
            }

            return k;
        }
        // fewer than two points left: the closest points' contact (0x92AE77; with one left the exe
        // also takes its distance to the last plane, 0x92AE4F, and drops it)
    }

    // 0x92AE7E: one contact from the closest points, within the radius
    const f32 separation = g.distance.x - capsule.radius;
    if (!(separation <= 0.0f)) return 0;
    Contact& c = out[0];
    c.normal = n.xyz();
    c.separation = separation;
    c.pointA = g.onA.xyz();
    c.featureId = 0;
    c.pointB = (g.onB - radius * n).xyz();
    c.key = kConvexKey;

    return 1;
}

}  // namespace LyN::MotionLibrary
