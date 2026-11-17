#include "MotionLibrary/Collision/CollideConvex.h"

#include <bit>
#include <cmath>
#include <vector>

#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Collision/Gjk.h"
#include "MotionLibrary/Collision/PolytopeContacts.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Collision/Polytope.h"

// CollideConvex (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   collide_capsule_capsule.cpp        (no class of its own)
//   collide_capsule_hull.cpp           (no class of its own)
//   collide_hull_hull.cpp              (no class of its own)

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kTolerance = 1e-05f;     // 0xC6C3B0, 0xCB28A0
constexpr f32 kParallelCosine = 0.997f;  // 0xCB37F0
constexpr u32 kStartTag = 0x80000000u;  // the feature id of A's first end (esi)
constexpr u32 kEndTag = 0x81000000u;    // ... of its second end ([ebp−0x78])

// A point of A's clipped segment and its feature id
struct Tagged {
    V4 p;
    u32 tag = 0;
};

// 0x92E520 / 0x92E6F0 (this, B's frame, A's frame): A's frame in B's. The rotation's rows are A's
// axes in B's (each (y + x) + z of the axes' products), the translation A's origin in B's frame
// plus B's origin negated in it: the dot products of B's rows with each, summed (x + y) + z
// (which rounds as (y + x) + z does)
Frame relativeFrame(const Frame& b, const Frame& a) {
    auto row = [&](V4 ai) { return V4{dot3(ai, b.r0), dot3(ai, b.r1), dot3(ai, b.r2), 0}; };
    const V4 ta{dot3(b.r0, a.t), dot3(b.r1, a.t), dot3(b.r2, a.t), 0};
    const V4 negB = -b.t;
    const V4 tb{dot3(b.r0, negB), dot3(b.r1, negB), dot3(b.r2, negB), 0};

    return {row(a.r0), row(a.r1), row(a.r2), ta + tb};
}

// The point on B's segment (q0 + t·d2, t clamped to the segment: its end q0 for a projection that
// isn't above 0, q1 when d2·d2 isn't above it) nearest `p` (0x92D9B0 and 0x92DA54)
V4 nearestOnSegment(V4 p, V4 q0, V4 q1, V4 d2) {
    const f32 along = dot3(d2, p - q0);
    if (along <= 0.0f) return q0;
    const f32 dd = dot3(d2, d2);
    if (dd <= along) return q1;

    return V4::splat(along / dd) * d2 + q0;
}

}  // namespace

u32 collideCapsuleCapsule(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& ca = static_cast<const ShapeCapsule&>(*pair.shapeA);
    const auto& cb = static_cast<const ShapeCapsule&>(*pair.shapeB);
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);  // 0x92E3A0
    const f32 hA = ca.halfLength, rA = ca.radius, hB = cb.halfLength, rB = cb.radius;
    const V4 zero{};
    const V4 one = V4::splat(1.0f);                       // 0xD25210
    const f32 sum = rB + rA;                               // the radii's sum, B's first
    const f32 coincident = sum * kTolerance * 0.5f;       // [ebp−0x190]

    // A's segment in B's frame: its start P and its direction D; B's segment Q0 to Q0 + d2
    const Frame rel = relativeFrame(fb, fa);
    const V4 P = rel.apply(V4{0, -hA, 0, 0});
    const V4 D = mulRows(rel.rotation(), V4{0, hA * 2.0f, 0, 0});
    const V4 Q0{0, -hB, 0, 0};
    const V4 d2{0, hB * 2.0f, 0, 0};
    const V4 cosine = dot4(d2, D) / (V4::splat(hB * 2.0f) * V4::splat(hA * 2.0f));

    // The contacts are written in B's frame, then turned to the world through it
    auto world = [&](Contact& k, V4 normal, f32 separation, V4 pointA, u32 tag, V4 pointB) {
        k.normal = mulRows(fb.rotation(), normal).xyz();
        k.separation = separation;
        k.pointA = fb.apply(pointA).xyz();
        k.featureId = tag;
        k.pointB = fb.apply(pointB).xyz();
        k.key = 0xFFFF0000u;
    };

    if (kParallelCosine < std::fabs(cosine.x)) {
        // Nearly parallel: A's segment clipped to B's slab, first by Y ≥ −hB (the plane −u)
        const V4 u = d2 / V4::splat(hB * 2.0f);
        const V4 negU = -u;
        const f32 c1 = dot3(negU, Q0);
        const V4 Q1 = d2 + Q0;
        const f32 c2 = dot3(Q1, u);
        const V4 E = D + P;
        const f32 distP = dot3(negU, P) - c1;
        const f32 distE = dot3(negU, E) - c1;
        Tagged first[2];
        u32 count = 0;

        if (distP <= 0.0f) first[count++] = {P, kStartTag};
        if (distE <= 0.0f) first[count++] = {E, kEndTag};
        if (distE * distP < 0.0f) {
            const f32 t = distP / (distP - distE);
            const V4 crossing = V4::splat(t) * (E - P) + P;
            first[count++] = {crossing, 0.0f < distP ? kStartTag : kEndTag};
        }

        if (count == 2) {
            // ... then by Y ≤ hB (the plane u)
            const V4 p0 = first[0].p, p1 = first[1].p;
            const f32 d0 = dot3(u, p0) - c2;
            const f32 d1 = dot3(u, p1) - c2;
            Tagged second[2];
            u32 kept = 0;

            if (d0 <= 0.0f) second[kept++] = first[0];
            if (d1 <= 0.0f) second[kept++] = first[1];
            if (d1 * d0 < 0.0f) {
                const f32 t = d0 / (d0 - d1);
                const V4 crossing = V4::splat(t) * (p1 - p0) + p0;
                second[kept++] = {crossing, 0.0f < d0 ? first[0].tag : first[1].tag};
            }

            if (kept == 2) {
                // Each point against its nearest point on B's segment: a contact within the sum
                const V4 s0 = second[0].p, s1 = second[1].p;
                const V4 c0 = nearestOnSegment(s0, Q0, Q1, d2);
                const V4 v0 = c0 - s0;
                const V4 len0v = dot4(v0, v0);
                const V4 c1p = nearestOnSegment(s1, Q0, Q1, d2);
                const V4 v1 = c1p - s1;
                const V4 len1v = dot4(v1, v1);
                const f32 len0 = std::sqrt(len0v.x), len1 = std::sqrt(len1v.x);

                // The normals: each direction over its length, a tiny one taking the other's, both
                // tiny a unit vector perpendicular to D (0x90FC20)
                V4 n0, n1;
                if (kTolerance < len0) {
                    n0 = v0 / V4::splat(len0);
                    n1 = kTolerance < len1 ? v1 / V4::splat(len1) : n0;
                } else if (kTolerance < len1) {
                    n1 = v1 / V4::splat(len1);
                    n0 = n1;
                } else {
                    V4 p = perpendicular(D);
                    n0 = n1 = (one / sqrt4(dot4(p, p))) * p;
                }

                u32 n = 0;
                if (len0 <= sum) {
                    world(out[n++], n0, len0 - sum, n0 * V4::splat(rA) + s0, second[0].tag, c0 - n0 * V4::splat(rB));
                }

                if (len1 <= sum) {
                    world(out[n++], n1, len1 - sum, n1 * V4::splat(rA) + s1, second[1].tag, c1p - n1 * V4::splat(rB));
                }

                return n;
            }
        }
    }

    // The segments' closest points (Eberly's, the overlap test's 0x92E0A0): A's P + s·D against
    // B's Q0 + t·d2
    const V4 r = P - Q0;
    const f32 a = dot3(D, D);
    const f32 tolerance = a * kTolerance;
    const f32 b = dot3(d2, D);
    const f32 e = dot3(d2, d2);
    const f32 c = dot3(r, D);
    const f32 f = dot3(r, d2);
    const f32 denominator = e * a - b * b;
    f32 sN, sD, tN, tD;

    if (std::fabs(denominator) <= tolerance) {
        // Parallel: s from 0, t from f / e
        sN = 0.0f;
        sD = e;
        tN = f;
        tD = e;
    } else {
        sN = f * b - c * e;
        tN = a * f - c * b;
        sD = denominator;
        tD = denominator;
        if (sN < 0.0f) {
            sN = 0.0f;
            tN = f;
            tD = e;
        } else if (denominator < sN) {
            sN = denominator;
            tN = f + b;
            tD = e;
        }
    }

    f32 sc, tc;

    // [the end of B's segment reached: s from the projection of that end on A's, clamped]
    auto clampedS = [&](f32 n) { return n < 0.0f ? 0.0f : (a < n ? 1.0f : n / a); };
    if (tN < 0.0f) {
        tc = 0.0f;
        sc = clampedS(-c);
    } else if (tD < tN) {
        tc = 1.0f;
        sc = clampedS(b + (-c));
    } else {
        sc = sN / sD;
        tc = tN / tD;
    }

    const V4 Pnear = P + D * V4::splat(sc);
    const V4 Qnear = Q0 + d2 * V4::splat(tc);
    const V4 diff = (r + D * V4::splat(sc)) - d2 * V4::splat(tc);
    const V4 distance2 = dot4(diff, diff);

    if (!(distance2.x <= sum * sum)) return 0;
    const f32 length = std::sqrt(distance2.x);
    V4 n = Qnear - Pnear;
    if (std::fabs(length - 0.0f) <= coincident) {
        // The segments meet: the axes' cross product, a vector perpendicular to A's when that is
        // tiny as well
        n = cross4(d2, D);
        const V4 m = abs4(n - zero);
        if (m.x <= kTolerance && m.y <= kTolerance && m.z <= kTolerance && m.w <= kTolerance) n = perpendicular(D);
    }

    n = (one / sqrt4(dot4(n, n))) * n;  // 0x8DF5B0
    world(out[0], n, length - sum, n * V4::splat(rA) + Pnear, 0, Qnear - n * V4::splat(rB));
    return 1;
}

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

u32 collideHullHull(const CollisionPair& pair, Contact* out, u32 max) {
    // 0x92F250
    const Polytope& a = static_cast<const ShapeConvex&>(*pair.shapeA).polytope();
    const Polytope& b = static_cast<const ShapeConvex&>(*pair.shapeB).polytope();
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);
    const SatResult axis = querySat(fa, a, fb, b, pair.edgeAxes);

    return polytopeContacts(out, max, fa, a, fb, b, axis, pair.patchFilter);
}

}  // namespace LyN::MotionLibrary
