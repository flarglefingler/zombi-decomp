#include "mot/collision/collide_box_capsule.h"

#include <bit>
#include <cmath>

#include "mot/collision/box_polytope.h"
#include "mot/collision/gjk_box_segment.h"
#include "mot/collision/polytope_contacts.h"
#include "mot/shapes/shape_box.h"
#include "mot/shapes/shape_capsule.h"

namespace mot {

namespace {

constexpr f32 kApart = std::bit_cast<f32>(0x34000000u);     // 0xCB37A0: FLT_EPSILON
constexpr f32 kParallel = std::bit_cast<f32>(0x3F7F3B64u);  // 0xCB37F0: 0.997
constexpr f32 kLeast = -3.4028235e38f;                      // 0xCB28F0
constexpr u32 kConvexKey = 0xFFFF0000u;
const V4 kOne = V4::splat(1.0f);  // 0xD25210

// 0x92CC50: the pair's frames with their w lanes masked (0xDB5B20)
Frame maskedFrame(const Frame& f) { return {f.r0.masked(), f.r1.masked(), f.r2.masked(), f.t.masked()}; }

// A point of the clipped segment: its position (w cleared) and the feature id its w lane carries
// (0x80000000 | the face for the segment's first end, 0x81000000 | the face for its second)
struct SegmentPoint {
    V4 p;
    u32 feature = 0;
};

// The segment's two points against a plane (inside: n·p ≤ d), as 0x92A530 inlines it four times
// (0x92A7F8, 0x92AA09, 0x92ACB6, 0x92AF2D, the last with 0x8CB110's distances) and 0x92C0D0 loops
// it (0x92C2D8): each point inside kept in order, then, when they're strictly on either side, the
// crossing p0 + (p1 − p0)·d0 / (d0 − d1) with the feature id of the point outside; returns the
// count (0 to 2)
u32 clipSegment(SegmentPoint out[2], const SegmentPoint in[2], V4 n, f32 d) {
    const f32 d0 = dot3(n, in[0].p) - d;
    const f32 d1 = dot3(n, in[1].p) - d;
    u32 count = 0;
    if (d0 <= 0.0f) out[count++] = in[0];
    if (d1 <= 0.0f) out[count++] = in[1];
    if (d1 * d0 < 0.0f) {
        const f32 t = d0 / (d0 - d1);
        out[count].p = (in[1].p - in[0].p) * V4::splat(t) + in[0].p;
        out[count].feature = 0.0f < d0 ? in[0].feature : in[1].feature;
        count++;
    }
    return count;
}

// 0x92C690: the box's face along n: the axis whose component of n in the box's frame is the
// largest (|x| < |y| picks y unless |y| < |z|; else z when |x| < |z|), times two, plus one when
// that component is negative
u32 boxFaceAlong(const Frame& f, V4 n) {
    const V4 l = rowDots(f.rotation(), n);
    const f32 ax = std::fabs(l.x), ay = std::fabs(l.y), az = std::fabs(l.z);
    u32 axis;
    if (ax < ay) axis = ay < az ? 2 : 1;
    else axis = ax < az ? 2 : 0;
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

// 0x92CAB0: the box's faces against the segment: each face's plane in the world, the nearer end's
// distance (MINPS); the first positive one ends the search, else the largest
struct FaceAxis {
    f32 separation = kLeast;
    i32 face = -1;
};
FaceAxis segmentFaceAxis(const Frame& f, const Polytope& box, V4 p0, V4 p1) {
    FaceAxis best;
    for (u32 i = 0; i < box.faceCount; i++) {
        const PolytopeFace& pf = box.faces[i];
        const V4 n = mulRows(f.rotation(), V4::from(pf.normal));
        const f32 d = dot3(f.t, n) + pf.offset;
        const f32 d0 = dot3(p0, n) - d, d1 = dot3(p1, n) - d;
        const f32 m = d0 < d1 ? d0 : d1;
        if (0.0f < m) return {m, i32(i)};
        if (best.separation < m) best = {m, i32(i)};
    }
    return best;
}

// 0x92C770: the box's edges against the segment, in the box's frame: an edge whose two faces' normals
// lie on either side of the segment's direction u (their products with u of opposite signs, below
// −1e−6) gives the axis (the edge × the segment, normalised; none below 0.001 long), turned out of
// the box by the faces' normals, and the separation along it from the edge's first point to the
// segment's; the first positive one ends the search, else the largest
struct EdgeAxis {
    f32 separation = kLeast;
    i32 edge = -1;
    i32 segmentEdge = -1;
};
EdgeAxis segmentEdgeAxis(const Frame& f, const Polytope& box, V4 p0, V4 p1) {
    const V4 q0 = rowDots(f.rotation(), p0 - f.t);
    const V4 q1 = rowDots(f.rotation(), p1 - f.t);
    const V4 e = q1 - q0;
    const V4 u = (kOne / sqrt4(dot4(e, e))) * e;
    const f32 crossing = -std::bit_cast<f32>(0x358637BDu);  // 0xD251B0: −1e−6
    EdgeAxis best;
    for (u32 i = 0; i < box.edgeCount; i++) {
        const PolytopeEdge& edge = box.edges[i];
        const V4 n0 = V4::from(box.faces[edge.f0].normal), n1 = V4::from(box.faces[edge.f1].normal);
        if (!(dot3(n1, u) * dot3(n0, u) < crossing)) continue;
        const V4 g = q0 - q1;
        const V4 a = V4::from(box.points[edge.v0]);
        const V4 axis = cross4(a - V4::from(box.points[edge.v1]), g);
        const V4 length = sqrt4(dot4(axis, axis));
        f32 s = kLeast;
        if (!(length.x < std::bit_cast<f32>(0x3A83126Fu))) {  // 0xCB28B0: 0.001
            V4 n = axis / length;
            if (dot3(n1 + n0, n) < 0.0f) n = -n;
            s = dot3(q0, n) - dot3(n, a);
        }
        if (0.0f < s) return {s, i32(i), 0};
        if (best.separation < s) best = {s, i32(i), 0};
    }
    return best;
}

// 0x92C5D0: the face's axis when it's positive; else the edge's when it's positive or beats the
// face's × 0.98 + 0.01; type 0 a face, 2 an edge
struct SegmentAxis {
    i32 type = 0;
    i32 a = -1, b = -1;
    f32 separation = 0;
};
SegmentAxis segmentAxis(const Frame& f, const Polytope& box, V4 p0, V4 p1) {
    const FaceAxis face = segmentFaceAxis(f, box, p0, p1);
    if (0.0f < face.separation) return {0, face.face, -1, face.separation};
    const EdgeAxis edge = segmentEdgeAxis(f, box, p0, p1);
    const f32 biased = face.separation * std::bit_cast<f32>(0x3F7AE148u) + std::bit_cast<f32>(0x3C23D70Au);
    if (0.0f < edge.separation || biased < edge.separation) return {2, edge.edge, edge.segmentEdge, edge.separation};
    return {0, face.face, -1, face.separation};
}

// 0x92C0D0 (not swapped): the box's face against the segment: its plane in the world, the segment
// clipped by its side planes (0x8934F0; nothing left, no contact), each point below the plane a
// contact: the face's normal, the separation (its distance) − r, on the box the point taken onto
// the plane, on the capsule the point − r·n
u32 segmentFaceContacts(Contact* out, const Frame& f, const Polytope& box, const V4 seg[2], V4 radius, u32 face) {
    const PolytopeFace& pf = box.faces[face];
    const V4 n = mulRows(f.rotation(), V4::from(pf.normal));
    const f32 d = dot3(f.t, n) + pf.offset;
    ClipPlane planes[0x80];
    const u32 planeCount = polytopeSidePlanes(planes, f, box, face);
    SegmentPoint bufA[2] = {{seg[0].masked(), 0x80000000u | (face & 0xFFF)}, {seg[1].masked(), 0x81000000u | (face & 0xFFF)}};
    SegmentPoint bufB[2];
    SegmentPoint* in = bufA;
    SegmentPoint* other = bufB;
    u32 count = 2;
    for (u32 k = 0; k < planeCount; k++) {
        const V4 pn = V4::from(planes[k].n);
        const f32 pd = planes[k].d;
        if (count == 1) {
            if (0.0f < dot3(in[0].p, pn) - pd) count = 0;
            else other[0] = in[0];
        } else if (count == 2) {
            count = clipSegment(other, in, pn, pd);
        }
        SegmentPoint* t = in;
        in = other;
        other = t;
        if (count == 0) return 0;
    }
    u32 made = 0;
    for (u32 i = 0; i < count; i++) {
        const V4 p = in[i].p;
        const f32 s = dot3(n, p) - d;
        if (!(s <= 0.0f)) continue;
        Contact& c = out[made++];
        c.normal = n.xyz();
        c.separation = s - radius.x;
        c.pointA = (p - V4::splat(s) * n).xyz();
        c.featureId = 0;
        c.pointB = (p - radius * n).xyz();
        c.key = kConvexKey;
    }
    return made;
}

// 0x92BB30 (not swapped): the box's edge against the segment: their closest points (the clamped
// parameters as Eberly's, parallel when |a·e − b²| ≤ a·1e−5), the normal the edge × the segment
// normalised, turned out of the box by the edge's two faces' normals; the separation −(d² + r),
// d the closest points' distance, squared where its depth is d + r (known-bugs.md #NEW-1)
u32 segmentEdgeContact(Contact* out, const Frame& f, const Polytope& box, const V4 seg[2], V4 radius, u32 index) {
    const PolytopeEdge& edge = box.edges[index];
    const V4 n0 = mulRows(f.rotation(), V4::from(box.faces[edge.f0].normal));
    const V4 n1 = mulRows(f.rotation(), V4::from(box.faces[edge.f1].normal));
    const V4 p = f.apply(V4::from(box.points[edge.v0]));
    const V4 q = f.apply(V4::from(box.points[edge.v1]));
    const V4 d1 = q - p, d2 = seg[1] - seg[0], r = p - seg[0];
    const f32 a = dot3(d1, d1), b = dot3(d2, d1), e = dot3(d2, d2), c = dot3(d1, r), ff = dot3(d2, r);
    const f32 denom = e * a - b * b;
    f32 sN, sD, tN, tD;
    if (std::fabs(denom) <= a * std::bit_cast<f32>(0x3727C5ACu)) {  // 0xCB28A0: 1e−5
        sN = 0.0f, sD = e, tN = ff, tD = e;
    } else {
        sN = ff * b - c * e, tN = ff * a - c * b, sD = denom, tD = denom;
        if (sN < 0.0f) {
            sN = 0.0f, tN = ff, tD = e;
        } else if (denom < sN) {
            sN = denom, tN = ff + b, tD = e;
        }
    }
    f32 sc, tc;
    if (tN < 0.0f) {
        tc = 0.0f;
        const f32 m = -c;
        sc = m < 0.0f ? 0.0f : a < m ? 1.0f : m / a;
    } else if (tD < tN) {
        tc = 1.0f;
        const f32 m = -c + b;
        sc = m < 0.0f ? 0.0f : a < m ? 1.0f : m / a;
    } else {
        sc = sN / sD;
        tc = tN / tD;
    }
    const V4 tb = d2 * V4::splat(tc);
    const V4 sa = d1 * V4::splat(sc);
    const V4 axis = cross4(d1, d2);
    const V4 diff = (sa + r) - tb;
    V4 n = (kOne / sqrt4(dot4(axis, axis))) * axis;
    if (dot3(n1 + n0, n) < 0.0f) n = -n;
    Contact& k = out[0];
    k.normal = n.xyz();
    k.separation = -(dot3(diff, diff) + radius.x);
    k.pointA = (sa + p).xyz();
    k.featureId = 0;
    k.pointB = ((tb + seg[0]) - radius * n).xyz();
    k.key = kConvexKey;
    return 1;
}

}  // namespace

u32 collideBoxCapsule(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeA);
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeB);
    const Frame fb = maskedFrame(pair.frameA), fc = maskedFrame(pair.frameB);
    const V4 he = V4::from(box.halfExtents);
    const V4 radius = V4::splat(capsule.radius);
    // 0x92A530: the capsule's core segment in the world, the GJK distance to the box (0x8CEF10's
    // support object, at most 16 steps)
    const V4 seg[2] = {fc.apply(V4{0.0f, -capsule.halfLength, 0.0f, 0.0f}), fc.apply(V4{0.0f, capsule.halfLength, 0.0f, 0.0f})};
    const GjkBoxSegmentResult g = gjkBoxSegment(fb, he, seg, 0x10);
    if (!(kApart < g.distance.x)) {
        // 0x92B24F: touching or crossing: the box as a polytope against the segment
        const BoxPolytope poly(box.halfExtents);
        const SegmentAxis axis = segmentAxis(fb, poly.polytope, seg[0], seg[1]);
        if (axis.type == 0) return segmentFaceContacts(out, fb, poly.polytope, seg, radius, u32(axis.a));
        if (axis.type == 2) return segmentEdgeContact(out, fb, poly.polytope, seg, radius, u32(axis.a));
        return 0;
    }
    // 0x92A6A4: apart: the normal from the box's point to the segment's, the box's face along it
    const V4 diff = g.onSegment - g.onBox;
    const V4 n = (kOne / sqrt4(dot4(diff, diff))) * diff;
    const u32 face = boxFaceAlong(fb, n);
    const V4 plane = boxFacePlane(fb, he, face);
    if (kParallel < std::fabs(dot3(plane.masked(), n))) {
        // 0x92A75E: the normal within 0.997 of the face's: the segment clipped by the face's four
        // side planes; two points left, a contact for each within the radius of the face's plane,
        // and none otherwise, without the closest points' (known-bugs.md #NEW-2)
        V4 planes[4];
        boxFaceSidePlanes(planes, fb, he, face);
        SegmentPoint a[2] = {{seg[0].masked(), 0x80000000u | (face & 0xFFF)}, {seg[1].masked(), 0x81000000u | (face & 0xFFF)}};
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
    c.pointA = g.onBox.xyz();
    c.featureId = 0;
    c.pointB = (g.onSegment - radius * n).xyz();
    c.key = kConvexKey;
    return 1;
}

}  // namespace mot
