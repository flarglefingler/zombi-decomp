#include "MotionLibrary/Collision/CollideBox.h"

#include <bit>
#include <cmath>

#include "MotionLibrary/Collision/Polytope.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Collision/gjk_box_segment.h"
#include "MotionLibrary/Collision/PolytopeContacts.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"

// CollideBox (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   collide_box_box.cpp                (no class of its own)
//   collide_box_capsule.cpp            (no class of its own)
//   collide_box_hull.cpp               (no class of its own)

namespace LyN::MotionLibrary {

namespace {

// 0x929B00's result: the reference face's outward normal and the separation along it, the face
// (+0x10: 0 +x, 1 −x, 2 +y, 3 −y, 4 +z, 5 −z of the reference box) and the axis (+0x11: 0–2 A's,
// 3–5 B's)
struct FaceAxis {
    V4 normal;
    f32 separation = 0;
    u8 face = 0, axis = 0;
};

// 0x929B00: false when separated
bool faceAxes(const Frame& a, V4 ha, const Frame& b, V4 hb, FaceAxis& out) {
    // B's axes in A's frame and A's in B's (0x8E1E30's inverses, 0x88C560), their magnitudes
    const M34 c = mulBA(inverse3(a.rotation()), b.rotation());
    const M34 d = mulBA(inverse3(b.rotation()), a.rotation());
    const V4 c0 = abs4(c.r0), c1 = abs4(c.r1), c2 = abs4(c.r2);
    const V4 d0 = abs4(d.r0), d1 = abs4(d.r1), d2 = abs4(d.r2);
    const V4 t = b.t - a.t;
    const V4 ta = rowDots(a.rotation(), t);
    const V4 tb = rowDots(b.rotation(), t);

    // Each box's extent along the other's axes, then the separations
    const V4 extB = hb.zzzz() * c2 + (hb.yyyy() * c1 + hb.xxxx() * c0);
    const V4 extA = ha.zzzz() * d2 + (ha.yyyy() * d1 + ha.xxxx() * d0);
    const V4 sa = (abs4(ta) - ha) - extB;
    const V4 sb = (abs4(tb) - hb) - extA;
    const V4 m = max4(sa, sb);

    if (!(m.x <= 0.0f && m.y <= 0.0f && m.z <= 0.0f && m.w <= 0.0f)) return false;

    // The best face, biased toward the first: best × 0.98 + h × 0.01 (0xCB37E0, 0xCB37C0) < s
    f32 best = sa.x;
    u8 axis = 0, face;
    V4 n;

    if (0.0f < ta.x) {
        face = 0;
        n = a.r0;
    } else {
        n = -a.r0;
        face = 1;
    }

    auto beats = [&](f32 s, f32 h) { return best * 0.98f + h * 0.01f < s; };
    if (beats(sa.y, ha.y)) {
        best = sa.y;
        axis = 1;
        if (0.0f < ta.y)
            n = a.r1, face = 2;
        else
            n = -a.r1, face = 3;
    }

    if (beats(sa.z, ha.z)) {
        best = sa.z;
        axis = 2;
        if (0.0f < ta.z)
            n = a.r2, face = 4;
        else
            n = -a.r2, face = 5;
    }

    if (beats(sb.x, hb.x)) {
        best = sb.x;
        axis = 3;
        if (0.0f < tb.x)
            n = -b.r0, face = 1;
        else
            n = b.r0, face = 0;
    }

    if (beats(sb.y, hb.y)) {
        best = sb.y;
        axis = 4;
        if (0.0f < tb.y)
            n = -b.r1, face = 3;
        else
            n = b.r1, face = 2;
    }

    if (beats(sb.z, hb.z)) {
        best = sb.z;
        axis = 5;
        if (0.0f < tb.z)
            n = -b.r2, face = 5;
        else
            n = b.r2, face = 4;
    }

    out = {n, best, face, axis};
    return true;
}

// 0x9274E0: the reference box's four side planes for its face (the slabs of its two other axes,
// (∓u, h_u ∓ t·u), (∓v, h_v ∓ t·v)) and the face's plane (n, n·t + h along it) as the fifth
void referencePlanes(ClipPlane planes[5], const FaceAxis& ax, const Frame& a, V4 ha, const Frame& b, V4 hb) {
    const bool onA = ax.axis < 3;
    const Frame& f = onA ? a : b;
    const V4 h = onA ? ha : hb;
    const u32 k = ax.axis % 3;
    const V4 rows[3] = {f.r0, f.r1, f.r2};
    const f32 hs[3] = {h.x, h.y, h.z};
    const u32 iu = k == 0 ? 1 : 0, iv = k == 2 ? 1 : 2;
    const V4 u = rows[iu], v = rows[iv];
    const f32 tu = dot3(f.t, u), tv = dot3(f.t, v);

    planes[0] = {(-u).xyz(), hs[iu] - tu};
    planes[1] = {u.xyz(), hs[iu] + tu};
    planes[2] = {(-v).xyz(), hs[iv] - tv};
    planes[3] = {v.xyz(), hs[iv] + tv};
    const V4 n = ax.normal.masked();
    planes[4] = {n.xyz(), dot3(f.t, n) + hs[k]};
}

// 0x926FE0: the incident box's face most opposed to the normal (its largest component of
// −(rows·n), the first of equals between x and y, then z), as four points in the world with their
// feature ids (((A's axis ? 2 : 6) << 18 | corner pair code) << 12 | the reference face)
u32 incidentQuad(ClipPoint* out, const FaceAxis& ax, const Frame& a, V4 ha, const Frame& b, V4 hb) {
    const bool onA = ax.axis < 3;
    const Frame& f = onA ? b : a;
    const V4 h = onA ? hb : ha;
    const V4 m = -rowDots(f.rotation(), ax.normal.masked());
    const V4 am = abs4(m);
    u32 k;

    if (am.x < am.y)
        k = (am.y < am.z) ? 2 : 1;
    else
        k = (am.x < am.z) ? 2 : 0;

    // The corners (signs of 0xCB2800 .. 0xCB2860; (1, 1, 1) the half extents unscaled) and codes
    struct Corner {
        f32 sx, sy, sz;
        u32 code;
    };

    static constexpr Corner kQuads[6][4] = {
        {{1, 1, 1, 0x1000}, {1, -1, 1, 0x4000}, {1, -1, -1, 0x8000}, {1, 1, -1, 0x5000}},        // +x
        {{-1, 1, 1, 0x2001}, {-1, -1, 1, 0x3001}, {-1, -1, -1, 0x7001}, {-1, 1, -1, 0x6001}},    // −x
        {{1, 1, 1, 0x1002}, {1, 1, -1, 0x5002}, {-1, 1, -1, 0x6002}, {-1, 1, 1, 0x2002}},        // +y
        {{1, -1, 1, 0x4003}, {1, -1, -1, 0x8003}, {-1, -1, -1, 0x7003}, {-1, -1, 1, 0x3003}},    // −y
        {{1, 1, 1, 0x1004}, {-1, 1, 1, 0x2004}, {-1, -1, 1, 0x3004}, {1, -1, 1, 0x4004}},        // +z
        {{1, 1, -1, 0x5005}, {-1, 1, -1, 0x6005}, {-1, -1, -1, 0x7005}, {1, -1, -1, 0x8005}}};   // −z
    const f32 comp = k == 0 ? m.x : (k == 1 ? m.y : m.z);
    const u32 quad = 2 * k + (0.0f < comp ? 0 : 1);
    const u32 side = (u32(!onA) * 4 + 2) * 0x40000;

    for (u32 i = 0; i < 4; i++) {
        const Corner& c = kQuads[quad][i];
        const V4 p = f.apply({h.x * c.sx, h.y * c.sy, h.z * c.sz, 0});
        out[i] = {p.x, p.y, p.z, ((side | c.code) << 12) | ax.face};
    }

    return 4;
}

}  // namespace

u32 collideBoxBox(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& boxA = static_cast<const ShapeBox&>(*pair.shapeA);
    const auto& boxB = static_cast<const ShapeBox&>(*pair.shapeB);
    const Frame a = masked(pair.frameA), b = masked(pair.frameB);
    const V4 ha = V4::from(boxA.halfExtents), hb = V4::from(boxB.halfExtents);
    FaceAxis ax;

    if (!faceAxes(a, ha, b, hb, ax)) return 0;
    ClipPlane planes[5];
    referencePlanes(planes, ax, a, ha, b, hb);
    ClipPoint poly[kClipMax];
    u32 n = incidentQuad(poly, ax, a, ha, b, hb);
    n = clipPolygon(poly, n, planes, 4);
    f32 sep[kClipMax];
    n = filterClipped(sep, poly, n, planes[4], pair.patchFilter);
    const V4 nw = ax.normal.masked();
    u32 count = 0;
    for (u32 i = 0; i < n; i++) {
        if (max <= count) return count;
        const f32 s = sep[i];
        if (!(s < 0.0f)) continue;
        const ClipPoint& p = poly[i];
        const V4 pw{p.x, p.y, p.z, 0};
        const V4 back = pw - nw * V4::splat(s);
        Contact& c = out[count++];

        if (ax.axis <= 2) {
            c.normal = nw.xyz();
            c.pointA = back.xyz();
            c.pointB = pw.xyz();
        } else {
            c.normal = (-nw).xyz();
            c.pointA = pw.xyz();
            c.pointB = back.xyz();
        }

        c.separation = s;
        c.featureId = p.w;
        c.key = 0xFFFF0000u;
    }

    return count;
}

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

u32 collideBoxHull(const CollisionPair& pair, Contact* out, u32 max) {
    // 0x92CD00
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const BoxPolytope boxPoly(box.halfExtents);
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);
    const SatResult axis = querySat(fa, boxPoly.polytope, fb, hull.polytope(), pair.edgeAxes);

    return polytopeContacts(out, max, fa, boxPoly.polytope, fb, hull.polytope(), axis, pair.patchFilter);
}

}  // namespace LyN::MotionLibrary
