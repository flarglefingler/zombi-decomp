#include "MotionLibrary/Collision/polytope_segment.h"

#include <bit>
#include <cmath>

#include "MotionLibrary/Collision/polytope_contacts.h"

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kLeast = -3.4028235e38f;  // 0xCB28F0
constexpr u32 kConvexKey = 0xFFFF0000u;
const V4 kOne = V4::splat(1.0f);  // 0xD25210

// 0x92CAB0: the faces against the segment: each face's plane in the world, the segment's nearer
// end's distance (MINPS); the first positive one ends the search, else the largest
struct FaceAxis {
    f32 separation = kLeast;
    i32 face = -1;
};

FaceAxis segmentFaceAxis(const Frame& f, const Polytope& poly, V4 p0, V4 p1) {
    FaceAxis best;
    for (u32 i = 0; i < poly.faceCount; i++) {
        const PolytopeFace& pf = poly.faces[i];
        const V4 n = mulRows(f.rotation(), V4::from(pf.normal));
        const f32 d = dot3(f.t, n) + pf.offset;
        const f32 d0 = dot3(p0, n) - d, d1 = dot3(p1, n) - d;
        const f32 m = d0 < d1 ? d0 : d1;

        if (0.0f < m) return {m, i32(i)};
        if (best.separation < m) best = {m, i32(i)};
    }

    return best;
}

// 0x92C770: the edges against the segment, in the polytope's frame: an edge whose two faces'
// normals lie on either side of the segment's direction u (their products with u multiplied
// below −1e−6) gives the axis (the edge × the segment, normalised; none below 0.001 long), turned
// out by the faces' normals, and the separation along it from the edge's first point to the
// segment's first end; the first positive one ends the search, else the largest
struct EdgeAxis {
    f32 separation = kLeast;
    i32 edge = -1;
    i32 segmentEdge = -1;
};

EdgeAxis segmentEdgeAxis(const Frame& f, const Polytope& poly, V4 p0, V4 p1) {
    const V4 q0 = rowDots(f.rotation(), p0 - f.t);
    const V4 q1 = rowDots(f.rotation(), p1 - f.t);
    const V4 e = q1 - q0;
    const V4 u = (kOne / sqrt4(dot4(e, e))) * e;
    const f32 crossing = -std::bit_cast<f32>(0x358637BDu);  // 0xD251B0: −1e−6
    EdgeAxis best;

    for (u32 i = 0; i < poly.edgeCount; i++) {
        const PolytopeEdge& edge = poly.edges[i];
        const V4 n0 = V4::from(poly.faces[edge.f0].normal), n1 = V4::from(poly.faces[edge.f1].normal);
        if (!(dot3(n1, u) * dot3(n0, u) < crossing)) continue;
        const V4 g = q0 - q1;
        const V4 a = V4::from(poly.points[edge.v0]);
        const V4 axis = cross4(a - V4::from(poly.points[edge.v1]), g);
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

}  // namespace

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

u32 clipSegmentByPlanes(SegmentPoint points[2], const ClipPlane* planes, u32 planeCount) {
    SegmentPoint other[2];
    u32 count = 2;
    for (u32 k = 0; k < planeCount; k++) {
        const V4 pn = V4::from(planes[k].n);
        const f32 pd = planes[k].d;
        if (count == 1) {
            if (0.0f < dot3(points[0].p, pn) - pd) count = 0;
        } else if (count == 2) {
            count = clipSegment(other, points, pn, pd);
            points[0] = other[0];
            points[1] = other[1];
        }
    }

    return count;
}

SegmentAxis segmentAxis(const Frame& f, const Polytope& poly, V4 p0, V4 p1) {
    // 0x92C5D0
    const FaceAxis face = segmentFaceAxis(f, poly, p0, p1);
    if (0.0f < face.separation) return {0, face.face, -1, face.separation};
    const EdgeAxis edge = segmentEdgeAxis(f, poly, p0, p1);
    const f32 biased = face.separation * std::bit_cast<f32>(0x3F7AE148u) + std::bit_cast<f32>(0x3C23D70Au);
    if (0.0f < edge.separation || biased < edge.separation) return {2, edge.edge, edge.segmentEdge, edge.separation};

    return {0, face.face, -1, face.separation};
}

u32 segmentFaceContacts(Contact* out, const Frame& f, const Polytope& poly, const V4 seg[2], V4 radius, u32 face,
                        bool swapped) {
    // 0x92C0D0: the face's plane in the world, the segment clipped by its side planes (0x8934F0;
    // nothing left, no contact), each point on or below the plane a contact: the separation (its
    // distance) − r, on the polytope the point taken onto the plane, on the capsule the point − r·n
    const PolytopeFace& pf = poly.faces[face];
    const V4 n = mulRows(f.rotation(), V4::from(pf.normal));
    const f32 d = dot3(f.t, n) + pf.offset;
    ClipPlane planes[kClipMax];
    const u32 planeCount = polytopeSidePlanes(planes, f, poly, face);
    SegmentPoint points[2] = {{seg[0].masked(), 0x80000000u | (face & 0xFFF)},
                              {seg[1].masked(), 0x81000000u | (face & 0xFFF)}};
    const u32 count = clipSegmentByPlanes(points, planes, planeCount);
    u32 made = 0;

    for (u32 i = 0; i < count; i++) {
        const V4 p = points[i].p;
        const f32 s = dot3(n, p) - d;
        if (!(s <= 0.0f)) continue;
        const V4 onPlane = p - V4::splat(s) * n;
        const V4 onCapsule = p - radius * n;
        Contact& c = out[made++];

        c.normal = swapped ? (-n).xyz() : n.xyz();
        c.separation = s - radius.x;
        c.pointA = swapped ? onCapsule.xyz() : onPlane.xyz();
        c.featureId = 0;
        c.pointB = swapped ? onPlane.xyz() : onCapsule.xyz();
        c.key = kConvexKey;
    }

    return made;
}

u32 segmentEdgeContact(Contact* out, const Frame& f, const Polytope& poly, const V4 seg[2], V4 radius, u32 index,
                       bool swapped) {
    // 0x92BB30: the closest points of the edge and the segment (the clamped parameters as
    // Eberly's, parallel when |a·e − b²| ≤ a·1e−5), the normal the edge × the segment normalised,
    // turned out by the edge's two faces' normals; the separation −(d² + r), d the closest points'
    // distance, squared where its depth is d + r (known-bugs.md #99)
    const PolytopeEdge& edge = poly.edges[index];
    const V4 n0 = mulRows(f.rotation(), V4::from(poly.faces[edge.f0].normal));
    const V4 n1 = mulRows(f.rotation(), V4::from(poly.faces[edge.f1].normal));
    const V4 p = f.apply(V4::from(poly.points[edge.v0]));
    const V4 q = f.apply(V4::from(poly.points[edge.v1]));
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
    const V4 onEdge = sa + p;
    const V4 onCapsule = (tb + seg[0]) - radius * n;
    Contact& k = out[0];

    k.normal = swapped ? (-n).xyz() : n.xyz();
    k.separation = -(dot3(diff, diff) + radius.x);
    k.pointA = swapped ? onCapsule.xyz() : onEdge.xyz();
    k.featureId = 0;
    k.pointB = swapped ? onEdge.xyz() : onCapsule.xyz();
    k.key = kConvexKey;

    return 1;
}

}  // namespace LyN::MotionLibrary
