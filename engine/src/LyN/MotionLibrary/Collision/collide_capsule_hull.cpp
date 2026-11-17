#include "MotionLibrary/Collision/collide_capsule_hull.h"

#include <bit>
#include <cmath>
#include <vector>

#include "MotionLibrary/Collision/gjk_hull.h"
#include "MotionLibrary/Collision/PolytopeContacts.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kConvexKey = 0xFFFF0000u;
const V4 kOne = V4::splat(1.0f);  // 0xD25210

// 0x92F060: the polytope's face whose normal in the world is the most along `dir` (the first of
// equals; −1 with no face)
i32 faceAlong(const Frame& f, const Polytope& poly, V4 dir) {
    f32 best = -3.4028235e38f;  // 0xCB28F0
    i32 face = -1;
    for (u32 i = 0; i < poly.faceCount; i++) {
        const V4 n = mulRows(f.rotation(), V4::from(poly.faces[i].normal));
        const f32 s = dot3(n, dir);
        if (best < s) {
            best = s;
            face = i32(i);
        }
    }

    return face;
}

}  // namespace

// 0x8936C0: the hull's face's side planes in the world, from its edges in the edge list's order:
// an edge whose first face is the face runs from its first point to its second, one whose second
// face is runs back; the plane's normal the edge × the face's normal, normalised, its offset taken
// at the edge's first point. (0x8934F0, the box's, walks the face's points instead.)
std::vector<ClipPlane> hullFaceSidePlanes(const ShapeConvex& hull, u32 face, const Frame& f) {
    const Polytope& poly = hull.polytope();
    const V4 m = V4::from(poly.faces[face].normal);
    std::vector<ClipPlane> planes;

    for (u32 i = 0; i < poly.edgeCount; i++) {
        const PolytopeEdge& e = poly.edges[i];
        const V4 p0 = V4::from(hull.points[e.v0]);
        V4 dir;

        if (e.f0 == face)
            dir = V4::from(hull.points[e.v1]) - p0;
        else if (e.f1 == face)
            dir = p0 - V4::from(hull.points[e.v1]);
        else
            continue;
        const V4 c = cross4(dir, m);
        const V4 n = (kOne / sqrt4(dot4(c, c))) * c;
        const f32 local = dot3(n, p0);
        const V4 nw = mulRows(f.rotation(), n.masked());

        planes.push_back({nw.xyz(), dot3(f.t, nw) + local});
    }

    return planes;
}

u32 collideCapsuleHull(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const Frame fc = masked(pair.frameA), fh = masked(pair.frameB);  // 0x92F1A0
    const V4 r = V4::splat(capsule.radius);
    const V4 h = V4::splat(capsule.halfLength);

    // 0x92E840: the capsule's core segment ((0, −1, 0) and (0, 1, 0) times the half length, 0xCB2270
    // and 0xD25160), the GJK distance to the hull; none beyond the radius
    const V4 seg[2] = {fc.apply(V4{0.0f, -1.0f, 0.0f, 0.0f} * h), fc.apply(V4{0.0f, 1.0f, 0.0f, 0.0f} * h)};
    const GjkResult g = gjkHullSegment(fh, hull, seg, 0x10);
    if (r.x < g.distance.x) return 0;
    const Polytope& poly = hull.polytope();
    if (!(std::bit_cast<f32>(0x34000000u) < g.distance.x)) {  // 0xCB37A0: FLT_EPSILON
        // 0x92EFE1: touching or crossing: the hull's polytope against the segment
        const SegmentAxis axis = segmentAxis(fh, poly, seg[0], seg[1]);
        if (axis.type == 0) return segmentFaceContacts(out, fh, poly, seg, r, u32(axis.a), true);
        if (axis.type == 2) return segmentEdgeContact(out, fh, poly, seg, r, u32(axis.a), true);

        return 0;
    }

    // 0x92E9CA: apart: the normal from the segment's point to the hull's, the hull's face facing it
    const V4 d = g.onA - g.onB;
    const V4 n = (kOne / sqrt4(dot4(d, d))) * d;
    const u32 face = u32(faceAlong(fh, poly, -n));
    const PolytopeFace& pf = poly.faces[face];
    const V4 m = mulRows(fh.rotation(), V4::from(pf.normal));
    const f32 offset = dot3(m, fh.t) + pf.offset;

    if (std::bit_cast<f32>(0x3F7F3B64u) < std::fabs(dot3(m, n))) {  // 0xCB37F0: 0.997
        // 0x92EB1F: the segment clipped by the face's side planes (0x8936C0); two points left, a
        // contact for each within the radius of the face's plane (tagged as the clip's), and none
        // otherwise, without the closest points'
        const std::vector<ClipPlane> planes = hullFaceSidePlanes(hull, face, fh);
        SegmentPoint points[2] = {{seg[0].masked(), 0x80000000u | (face & 0xFFF)},
                                  {seg[1].masked(), 0x81000000u | (face & 0xFFF)}};  // 0x92E7D0

        if (clipSegmentByPlanes(points, planes.data(), u32(planes.size())) == 2) {  // 0x92EE26
            const V4 out_n = -m;
            u32 made = 0;
            for (const SegmentPoint& sp : points) {
                const f32 s = dot3(sp.p, m) - offset;
                if (!(s <= r.x)) continue;
                Contact& c = out[made++];
                c.normal = out_n.xyz();
                c.separation = s - r.x;
                c.pointA = (out_n * r + sp.p).xyz();
                c.featureId = sp.feature;
                c.pointB = (out_n * V4::splat(s) + sp.p).xyz();
                c.key = kConvexKey;
            }

            return made;
        }
    }

    // 0x92ED8C: one contact from the closest points
    Contact& c = out[0];
    c.normal = n.xyz();
    c.separation = (g.distance - r).x;
    c.pointA = (n * r + g.onB).xyz();
    c.featureId = 0;
    c.pointB = g.onA.xyz();
    c.key = kConvexKey;

    return 1;
}

}  // namespace LyN::MotionLibrary
