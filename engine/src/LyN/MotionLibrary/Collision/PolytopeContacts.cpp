#include "MotionLibrary/Collision/PolytopeContacts.h"

#include <cmath>
#include <bit>

#include "MotionLibrary/Collision/Polytope.h"

// PolytopeContacts (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   polytope_contacts.cpp              (no class of its own)
//   polytope_segment.cpp               (no class of its own)

namespace LyN::MotionLibrary {

namespace {

// A point through a frame: ((r0·p.x + T) + r1·p.y) + r2·p.z per component (Frame::apply)
Vec3 apply3(const Frame& f, Vec3 p) { return f.apply(V4::from(p)).xyz(); }

// A direction through a frame's rotation: (r0·v.x + r1·v.y) + r2·v.z per component (mulRows)
Vec3 rotate3(const Frame& f, Vec3 v) { return mulRows(f.rotation(), V4::from(v)).xyz(); }

}  // namespace

u32 polytopeSidePlanes(ClipPlane* out, const Frame& fa, const Polytope& a, u32 ref) {
    // 0x8934F0: each edge × the face's normal, normalised, into the world
    const PolytopeFace& face = a.faces[ref];
    const Vec3 m = face.normal;
    u32 count = 0;
    Vec3 prev = a.points[a.indices[face.first + face.count - 1]];

    for (u32 k = 0; k < face.count; k++) {
        const Vec3 cur = a.points[a.indices[face.first + k]];
        const Vec3 e{cur.x - prev.x, cur.y - prev.y, cur.z - prev.z};
        Vec3 c{e.y * m.z - e.z * m.y, e.z * m.x - e.x * m.z, e.x * m.y - e.y * m.x};
        const f32 kk = 1.0f / std::sqrt((c.y * c.y + c.x * c.x) + c.z * c.z);

        c = {kk * c.x, kk * c.y, kk * c.z};
        const Vec3 cw = rotate3(fa, c);
        ClipPlane& pl = out[count++];
        pl.n = cw;
        pl.d = ((cw.y * fa.t.y + cw.x * fa.t.x) + cw.z * fa.t.z) + ((c.y * prev.y + c.x * prev.x) + c.z * prev.z);
        prev = cur;
    }

    return count;
}

namespace {

// 0x8BA5A0: B's face most opposed to the plane's normal (in B's frame; the first of equals)
u32 incidentFace(const Frame& fb, const Polytope& b, Vec3 n) {
    const Vec3 l{(n.y * fb.r0.y + n.x * fb.r0.x) + n.z * fb.r0.z, (fb.r1.y * n.y + fb.r1.x * n.x) + fb.r1.z * n.z,
                 (fb.r2.y * n.y + fb.r2.x * n.x) + fb.r2.z * n.z};
    auto along = [&](u32 i) {
        const Vec3 m = b.faces[i].normal;
        return (m.y * l.y + m.x * l.x) + m.z * l.z;
    };

    u32 best = 0;
    f32 least = along(0);
    for (u32 i = 1; i < b.faceCount; i++) {
        const f32 s = along(i);
        if (s < least) {
            least = s;
            best = i;
        }
    }

    return best;
}

// 0x893BC0: an edge pair's contact: the closest points of the two edges (in the world; the
// segments' parameters clamped as Eberly's), the normal A's edge × B's normalised, turned out of
// A by its two faces' normals; the separation the closest points' distance squared, negated
u32 edgeContact(Contact* out, u32 max, const Frame& fa, const Polytope& a, const Frame& fb, const Polytope& b,
                const SatResult& axis) {
    if (max == 0) return 0;
    const PolytopeEdge& ea = a.edges[axis.a];
    const PolytopeEdge& eb = b.edges[axis.b];
    const Vec3 f0 = a.faces[ea.f0].normal, f1 = a.faces[ea.f1].normal;
    const Vec3 p0 = apply3(fa, a.points[ea.v0]);
    const Vec3 q0 = apply3(fb, b.points[eb.v0]);
    const Vec3 pe = apply3(fa, a.points[ea.v1]);
    const Vec3 qe = apply3(fb, b.points[eb.v1]);
    const Vec3 d1{pe.x - p0.x, pe.y - p0.y, pe.z - p0.z};
    const Vec3 d2{qe.x - q0.x, qe.y - q0.y, qe.z - q0.z};
    const Vec3 r{p0.x - q0.x, p0.y - q0.y, p0.z - q0.z};
    const f32 aa = (d1.y * d1.y + d1.x * d1.x) + d1.z * d1.z;
    const f32 bb = (d2.y * d1.y + d2.x * d1.x) + d2.z * d1.z;
    const f32 ee = (d2.y * d2.y + d2.x * d2.x) + d2.z * d2.z;
    const f32 cc = (d1.y * r.y + d1.x * r.x) + d1.z * r.z;
    const f32 ff = (d2.y * r.y + d2.x * r.x) + d2.z * r.z;
    const f32 denom = ee * aa - bb * bb;
    f32 sN, sD, tN, tD;

    if (std::fabs(denom) <= aa * 1e-5f) {
        sN = 0.0f;
        sD = ee;
        tN = ff;
        tD = ee;
    } else {
        sN = ff * bb - cc * ee;
        tN = ff * aa - cc * bb;
        sD = denom;
        tD = denom;
        if (sN < 0.0f) {
            sN = 0.0f;
            tN = ff;
            tD = ee;
        } else if (denom < sN) {
            sN = denom;
            tN = ff + bb;
            tD = ee;
        }
    }

    f32 sc = 1.0f, tc = 0.0f;
    if (tN < 0.0f) {
        const f32 n = -cc;
        sc = n < 0.0f ? 0.0f : (aa < n ? 1.0f : n / aa);
    } else if (tD < tN) {
        tc = 1.0f;
        const f32 n = bb + -cc;
        sc = n < 0.0f ? 0.0f : (aa < n ? 1.0f : n / aa);
    } else {
        sc = sN / sD;
        tc = tN / tD;
    }

    const Vec3 sa{d1.x * sc, d1.y * sc, d1.z * sc};
    const Vec3 tb{d2.x * tc, d2.y * tc, d2.z * tc};
    const Vec3 diff{(sa.x + r.x) - tb.x, (sa.y + r.y) - tb.y, (sa.z + r.z) - tb.z};
    Vec3 n{d2.z * d1.y - d2.y * d1.z, d2.x * d1.z - d2.z * d1.x, d2.y * d1.x - d2.x * d1.y};
    const f32 k = 1.0f / std::sqrt((n.y * n.y + n.x * n.x) + n.z * n.z);

    n = {k * n.x, k * n.y, k * n.z};

    // A's two faces' normals in the world, summed
    const Vec3 w0 = rotate3(fa, f0), w1 = rotate3(fa, f1);
    const Vec3 s{(w1.x + w0.x) * n.x, (w1.y + w0.y) * n.y, (w1.z + w0.z) * n.z};
    if ((s.y + s.x) + s.z < 0.0f) n = {-n.x, -n.y, -n.z};
    Contact& c = out[0];
    c.normal = n;
    c.separation = -((diff.y * diff.y + diff.x * diff.x) + diff.z * diff.z);
    c.pointA = {sa.x + p0.x, sa.y + p0.y, sa.z + p0.z};
    c.featureId = 0;
    c.pointB = {tb.x + q0.x, tb.y + q0.y, tb.z + q0.z};
    c.key = 0xFFFF0000u;

    return 1;
}

// 0x894190: the reference face `ref` of A against B: its plane in the world; B's incident face
// (0x8BA5A0) into the world (0x893A20); A's face's side planes (0x8934F0); the clip (0x90F920); the
// points below the plane, their separations (0x90FDF0), the points within 1e−4 of an earlier one
// dropped (0x9102F0), four kept (0x90FED0) when `reduce` and more remain (0x90FC70). `swapped`:
// A is the pair's B (the normal negated, the points exchanged)
u32 faceContacts(Contact* out, u32 max, const Frame& fa, const Polytope& a, const Frame& fb, const Polytope& b, u32 ref,
                 bool reduce, bool swapped) {
    const PolytopeFace& face = a.faces[ref];
    const Vec3 m = face.normal;
    const Vec3 nw = rotate3(fa, m);
    const f32 dw = ((fa.t.y * nw.y + fa.t.x * nw.x) + fa.t.z * nw.z) + face.offset;
    const u32 inc = incidentFace(fb, b, nw);

    // 0x893A20: the incident face's points in the world
    ClipPoint poly[kClipMax];
    u32 n = 0;
    {
        const PolytopeFace& f = b.faces[inc];
        for (u32 k = 0; k < f.count; k++) {
            const Vec3 p = apply3(fb, b.points[b.indices[f.first + k]]);
            ClipPoint& o = poly[n++];
            o.x = p.x;
            o.y = p.y;
            o.z = p.z;
            o.w = ((((k & 0x3F) | (((swapped ? 4u : 0u) + 2u) << 6)) << 12 | (inc & 0xFFF)) << 12) | (ref & 0xFFF);
        }
    }

    // 0x8934F0: the side planes of A's face
    ClipPlane planes[kClipMax];
    const u32 planeCount = polytopeSidePlanes(planes, fa, a, ref);
    n = clipPolygon(poly, n, planes, planeCount);

    // 0x90FC70 against the reference plane
    f32 sep[kClipMax];
    const u32 kept = filterClipped(sep, poly, n, {nw, dw}, reduce);
    u32 count = 0;

    for (u32 i = 0; i < kept; i++) {
        if (max <= count) return count;
        const ClipPoint& p = poly[i];
        const f32 s = sep[i];
        const Vec3 onA{p.x - nw.x * s, p.y - nw.y * s, p.z - nw.z * s};
        Contact& c = out[count++];

        if (!swapped) {
            c.normal = nw;
            c.pointA = onA;
            c.pointB = {p.x, p.y, p.z};
        } else {
            c.normal = {-nw.x, -nw.y, -nw.z};
            c.pointA = {p.x, p.y, p.z};
            c.pointB = onA;
        }

        c.separation = s;
        c.featureId = 0;
        c.key = 0xFFFF0000u;
    }

    return count;
}

}  // namespace

u32 polytopeContacts(Contact* out, u32 max, const Frame& fa, const Polytope& a, const Frame& fb, const Polytope& b,
                     const SatResult& axis, bool reduce) {
    // 0x893B30
    switch (axis.type) {
        case 0:
            return faceContacts(out, max, fa, a, fb, b, u32(axis.a), reduce, false);
        case 1:
            return faceContacts(out, max, fb, b, fa, a, u32(axis.b), reduce, true);
        case 2:
            return edgeContact(out, max, fa, a, fb, b, axis);
        default:
            return 0;
    }
}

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
