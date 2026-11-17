#include "MotionLibrary/Collision/CollideTriangle.h"

#include <cmath>

#include "MotionLibrary/Collision/Polytope.h"
#include "MotionLibrary/Collision/PolytopeContacts.h"

// CollideTriangle (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   collide_triangle_box.cpp           (no class of its own)
//   collide_triangle_capsule.cpp       (no class of its own)
//   collide_triangle_hull.cpp          (no class of its own)
//   collide_triangle_sphere.cpp        (no class of its own)
//   closest_point_triangle.cpp         (no class of its own)

namespace LyN::MotionLibrary {

namespace {

// The triangle's faces' points (0xCB27B0) and edges (0xDB5914)
constexpr u16 kTriangleIndices[6] = {0, 1, 2, 2, 1, 0};
constexpr PolytopeEdge kTriangleEdges[3] = {{0, 1, 0, 1}, {1, 2, 0, 1}, {2, 0, 0, 1}};

}  // namespace

u32 collideTriangleBox(const ShapeBox& box, const Frame& frame, Vec3 a, Vec3 b, Vec3 c, Contact* out, u32 max,
                       bool reduce, bool edges) {
    // 0x8B8830: the box
    const BoxPolytope boxPoly(box.halfExtents);

    // The triangle: its normal (b − a) × (c − a) normalised, its two faces
    Vec3 n{(c.z - a.z) * (b.y - a.y) - (c.y - a.y) * (b.z - a.z), (c.x - a.x) * (b.z - a.z) - (c.z - a.z) * (b.x - a.x),
           (c.y - a.y) * (b.x - a.x) - (c.x - a.x) * (b.y - a.y)};
    const f32 k = 1.0f / std::sqrt((n.y * n.y + n.x * n.x) + n.z * n.z);

    n = {n.x * k, n.y * k, n.z * k};
    const Vec3 m{-n.x, -n.y, -n.z};
    const Vec3 triPoints[3] = {a, b, c};
    const PolytopeFace triFaces[2] = {{n, (n.y * a.y + n.x * a.x) + n.z * a.z, 3, 0},
                                      {m, (m.y * a.y + m.x * a.x) + m.z * a.z, 3, 3}};
    Polytope triPoly{triPoints, triFaces, kTriangleEdges, kTriangleIndices, 3, 2, 3};
    const Frame identity;
    const SatResult axis = querySat(frame, boxPoly.polytope, identity, triPoly, edges);

    return polytopeContacts(out, max, frame, boxPoly.polytope, identity, triPoly, axis, reduce);
}

namespace {

// 0xCB28A0: the triangle's edges' tolerance, and the parallel test's factor
constexpr f32 kInsideTolerance = 9.9999997e-06f;
constexpr f32 kTinyNormal = 9.9999997e-07f;        // 0xD251B0
constexpr f32 kFar = 3.4028235e38f;                // 0xCB2290

bool allLess3(V4 a, V4 b) { return a.x < b.x && a.y < b.y && a.z < b.z; }
bool allLessEqual4(V4 a, V4 b) { return a.x <= b.x && a.y <= b.y && a.z <= b.z && a.w <= b.w; }

// The triangle as the routines take it: its points, its edges (b − a, c − b, a − c) and its unit
// normal (the dispatcher's [EBP−0x80] block; the edges with their start points are its other one)
struct Triangle {
    V4 p[3];
    V4 edge[3];
    V4 normal;
};

struct SegmentEdge {
    V4 onSegment, onEdge;
    f32 dist2 = 0;
};

// The closest points of the segment p0 + s·d (s in [0, 1]) and the edge q + t·e (t in [0, 1]), as
// both 0x8B9000 and 0x8B9630 compute them: the unclamped solution's numerators b·f − c·e and
// a·f − c·b over a·e − b² (the segment's s first clamped, then the edge's t, s recomputed when t
// was), the parallel case (|a·e − b²| ≤ a·1e−5) with s = 0
SegmentEdge closestSegmentEdge(V4 p0, V4 d, V4 q, V4 e) {
    const V4 a = dot4(d, d);
    const V4 eps = dot4(d, d) * V4::splat(kInsideTolerance);
    const V4 b = dot4(d, e);
    const V4 r = p0 - q;
    const V4 ee = dot4(e, e);
    const V4 c = dot4(r, d);
    const V4 f = dot4(r, e);
    const V4 denom = a * ee - b * b;
    V4 sNum, tNum, sDen, tDen;
    const V4 ad = abs4(denom);

    if (ad.x <= eps.x && ad.y <= eps.y && ad.z <= eps.z && ad.w <= eps.w) {
        sNum = V4::splat(0.0f);
        tNum = f;
        sDen = ee;
        tDen = ee;
    } else {
        sNum = f * b - c * ee;
        tNum = a * f - c * b;
        sDen = tDen = denom;
        if (allLess3(sNum, V4::splat(0.0f))) {
            sNum = V4::splat(0.0f);
            tNum = f;
            tDen = ee;
        } else if (allLess3(denom, sNum)) {
            sNum = denom;
            tNum = f + b;
            tDen = ee;
        }
    }

    V4 s, t;
    const V4 zero = V4::splat(0.0f), one = V4::splat(1.0f);
    if (allLess3(tNum, zero)) {
        t = zero;
        const V4 mc = -c;
        if (allLess3(mc, zero))
            s = zero;
        else if (allLess3(a, mc))
            s = one;
        else
            s = mc / a;
    } else if (allLess3(tDen, tNum)) {
        t = one;
        const V4 x = -c + b;
        if (allLess3(x, zero))
            s = zero;
        else if (allLess3(a, x))
            s = one;
        else
            s = x / a;
    } else {
        s = sNum / sDen;
        t = tNum / tDen;
    }

    const V4 ds = d * s, et = e * t;
    SegmentEdge out;
    out.onSegment = p0 + ds;
    out.onEdge = et + q;
    const V4 gap = (r + ds) - et;
    out.dist2 = dot3(gap, gap);

    return out;
}

// 0x8D9BF0: whether the segment p0 + s·d pierces the triangle (Möller–Trumbore along the unit
// direction, barycentric tolerance `eps`, 0 ≤ t ≤ |d|)
bool segmentPiercesTriangle(V4 p0, V4 d, const Triangle& tri, f32 eps) {
    const V4 dir = (V4::splat(1.0f) / sqrt4(dot4(d, d))) * d;
    const V4 e2 = tri.p[2] - tri.p[0], e1 = tri.p[1] - tri.p[0];
    const V4 pvec = cross4(dir, e2);
    const V4 det = dot4(pvec, e1);

    if (det.x == 0.0f && det.y == 0.0f && det.z == 0.0f && det.w == 0.0f) return false;
    const V4 invDet = (V4::splat(1.0f) / det).masked();
    const V4 tvec = p0 - tri.p[0];
    const V4 u = dot4(tvec, pvec) * invDet;
    const V4 lo = V4::splat(-eps), hi = V4::splat(eps) + V4::splat(1.0f);

    if (allLess3(u, lo)) return false;
    if (allLess3(hi, u)) return false;
    const V4 qvec = cross4(tvec, e1);
    const V4 v = dot4(qvec, dir) * invDet;
    if (allLess3(v, lo)) return false;
    if (allLess3(hi, v + u)) return false;
    const V4 len2 = dot4(d, d);
    const V4 t = dot4(e2, qvec) * invDet;

    return allLessEqual4(V4::splat(0.0f), t) && allLessEqual4(t * t, len2);
}

void emit(Contact& out, V4 normal, f32 separation, V4 onMesh, V4 onCapsule, const Frame& mesh, u32 key) {
    out.normal = mulRows(mesh.rotation(), normal).xyz();
    out.separation = separation;
    out.pointA = mesh.apply(onMesh).xyz();
    out.featureId = 0;
    out.pointB = mesh.apply(onCapsule).xyz();
    out.key = key;
}

// The unit direction p − q, or the triangle's normal when every component is within 1e−6
V4 directionOr(V4 v, V4 fallback) {
    const V4 m = abs4(v);
    const V4 tiny = V4::splat(kTinyNormal);
    if (allLessEqual4(m, tiny)) return fallback;
    return (V4::splat(1.0f) / sqrt4(dot4(v, v))) * v;
}

// 0x8B9000: the segment crosses the triangle's plane
u32 crossing(const CapsuleSegment& seg, f32 radius, const V4 dist[2], const Triangle& tri, const Frame& mesh,
             Contact* out, u32 key) {
    V4 best = V4::splat(kFar), onSegment, onEdge;
    for (int k = 0; k < 3; k++) {
        const SegmentEdge se = closestSegmentEdge(seg.p0, seg.d, tri.p[k], tri.edge[k]);
        if (allLess3(V4::splat(se.dist2), best)) {
            best = V4::splat(se.dist2);
            onSegment = se.onSegment;
            onEdge = se.onEdge;
        }
    }

    V4 p, q, n;
    f32 separation;
    const V4 r = V4::splat(radius);

    if (segmentPiercesTriangle(seg.p0, seg.d, tri, kInsideTolerance)) {
        // The end nearest the plane, projected on it, when nearer than the edges
        p = onSegment;
        q = onEdge;
        const V4 ends[2] = {seg.p0, seg.p1};
        for (int i = 0; i < 2; i++) {
            const V4 s2 = dist[i] * dist[i];
            if (!allLess3(s2, best)) continue;
            q = ends[i] - tri.normal * dist[i];
            p = ends[i];
            best = s2;
        }

        const V4 v = q - p;
        n = directionOr(v, tri.normal);
        const V4 len = sqrt4(dot4(v, v));
        separation = (-len - r).x;
    } else {
        p = onSegment;
        q = onEdge;
        n = directionOr(p - q, tri.normal);
        const V4 gap = q - p;
        const V4 sep = sqrt4(dot4(gap, gap)) - r;
        if (!allLessEqual4(sep, V4::splat(0.0f))) return 0;
        separation = sep.x;
    }

    emit(out[0], n, separation, q, p - r * n, mesh, key);
    return 1;
}

// 0x8B9630: both ends on one side of the plane
u32 sameSide(const CapsuleSegment& seg, f32 halfLength, f32 radius, const V4 dist[2], const Triangle& tri,
             const Frame& mesh, Contact* out, u32 max, u32 key) {
    const V4 ends[2] = {seg.p0, seg.p1};
    const V4 negEps = -V4::splat(kInsideTolerance);
    bool inside[2];
    u32 insideCount = 0, outsideCount = 0;

    for (int i = 0; i < 2; i++) {
        bool in = true;
        for (int k = 0; k < 3 && in; k++) {
            const V4 m = cross4(tri.normal, tri.edge[k]);
            const V4 t = dot4(ends[i] - tri.p[k], m);
            in = allLessEqual4(negEps, t);
        }

        inside[i] = in;
        if (in)
            insideCount++;
        else
            outsideCount++;
    }

    u32 count = 0;
    const V4 r = V4::splat(radius);
    if (insideCount != 0) {
        // The capsule's reach below an inside end along the side's normal n': the radius when the
        // other end is farther from the plane, else from the axis' slope (cos limit L/√(L² + r²))
        const V4 l = V4::splat(halfLength);
        const V4 L = l + l;
        const V4 L2 = L * L;
        const V4 cosLimit = L / sqrt4(L2 + r * r);
        const V4 sum = dist[1] + dist[0];
        const V4 side = selectLess(sum, V4::splat(0.0f), -tri.normal, tri.normal);

        for (int i = 0; i < 2; i++) {
            if (max <= count) return count;
            if (!inside[i]) continue;
            const V4 p = ends[i];
            const V4 h = dot4(p - tri.p[0], tri.normal);
            const V4 q = p - h * tri.normal;
            const V4 axis = ends[1 - i] - p;
            const V4 u = (V4::splat(1.0f) / sqrt4(dot4(axis, axis))) * axis;
            const V4 cosT = -dot4(u, side);
            const V4 Lc = L * cosT;
            V4 reach;

            if (allLessEqual4(cosT, V4::splat(0.0f)))
                reach = r;
            else if (allLessEqual4(cosT, cosLimit))
                reach = r / sqrt4(V4::splat(1.0f) - cosT * cosT);
            else
                reach = sqrt4((r * r - L2) + Lc * Lc) + Lc;
            const V4 gap = q - p;
            const V4 sep = sqrt4(dot4(gap, gap)) - r;
            if (!allLessEqual4(sep, V4::splat(0.0f))) continue;
            emit(out[count], side, sep.x, q, p - reach * side, mesh, key);
            count++;
        }
    }

    if (outsideCount == 0 || max <= count) return count;

    // The nearest edge (one end outside) or the two nearest (both)
    SegmentEdge se[3];
    for (int k = 0; k < 3; k++) se[k] = closestSegmentEdge(seg.p0, seg.d, tri.p[k], tri.edge[k]);
    const f32 d0 = se[0].dist2, d1 = se[1].dist2, d2 = se[2].dist2;
    int pick[2] = {0, 0};
    if (outsideCount == 1) {
        if (d0 < d1)
            pick[0] = d0 < d2 ? 0 : 2;
        else
            pick[0] = d1 < d2 ? 1 : 2;
    } else if (d0 < d1) {
        pick[0] = 0;
        pick[1] = d2 < d1 ? 2 : 1;
    } else {
        pick[0] = 1;
        pick[1] = d2 < d0 ? 2 : 0;
    }

    for (u32 j = 0; j < outsideCount; j++) {
        if (max <= count) return count;
        const SegmentEdge& e = se[pick[j]];
        const V4 p = e.onSegment, q = e.onEdge;
        const V4 n = directionOr(p - q, tri.normal);
        const V4 gap = q - p;
        const V4 sep = sqrt4(dot4(gap, gap)) - r;

        if (!allLessEqual4(sep, V4::splat(0.0f))) continue;
        emit(out[count], n, sep.x, q, p - r * n, mesh, key);
        count++;
    }

    return count;
}

}  // namespace

u32 collideTriangleCapsule(const CapsuleSegment& seg, f32 halfLength, f32 radius, V4 a, V4 b, V4 c, const Frame& mesh,
                           Contact* out, u32 max, u32 key) {
    Triangle tri;
    tri.p[0] = a;
    tri.p[1] = b;
    tri.p[2] = c;
    tri.edge[0] = b - a;
    tri.edge[1] = c - b;
    tri.edge[2] = a - c;
    const V4 n = cross4(tri.edge[0], tri.edge[1]);
    tri.normal = n * (V4::splat(1.0f) / sqrt4(dot4(n, n)));
    const V4 dist[2] = {dot4(tri.normal, seg.p0 - a), dot4(tri.normal, seg.p1 - a)};
    const V4 prod = dist[1] * dist[0];
    if (allLessEqual4(V4::splat(0.0f), prod)) return sameSide(seg, halfLength, radius, dist, tri, mesh, out, max, key);

    return crossing(seg, radius, dist, tri, mesh, out, key);
}

namespace {

// The triangle's faces' points and edges (0xCB27B0, 0xDB5914), as the box routine's: kTriangleIndices and kTriangleEdges
// above (the hull routine's copy was identical, kept once)

// A direction through a frame's rotation, the scalar sums: (r0·v.x + r1·v.y) + r2·v.z
Vec3 rotateS(const Frame& f, Vec3 v) {
    return {(f.r0.x * v.x + f.r1.x * v.y) + f.r2.x * v.z, (f.r0.y * v.x + f.r1.y * v.y) + f.r2.y * v.z,
            (f.r0.z * v.x + f.r1.z * v.y) + f.r2.z * v.z};
}

// A point through a frame, the scalar sums: ((r0·p.x + r1·p.y) + r2·p.z) + T
Vec3 applyS(const Frame& f, Vec3 p) {
    const Vec3 r = rotateS(f, p);
    return {r.x + f.t.x, r.y + f.t.y, r.z + f.t.z};
}

// (a.y·b.y + a.x·b.x) + a.z·b.z
f32 dotS(Vec3 a, Vec3 b) { return (a.y * b.y + a.x * b.x) + a.z * b.z; }

// 0x9233D0: A's faces against B (FaceQuery as 0x8CC1F0's)
FaceQuery queryFacesS(const Frame& fa, const Polytope& a, const Frame& fb, const Polytope& b) {
    FaceQuery best;
    for (u32 i = 0; i < a.faceCount; i++) {
        const PolytopeFace& face = a.faces[i];
        const Vec3 n = rotateS(fa, face.normal);
        const f32 d = dotS(fa.t.xyz(), n) + face.offset;
        const Vec3 m{-n.x, -n.y, -n.z};
        const Vec3 dl{(fb.r0.x * m.x + fb.r0.y * m.y) + fb.r0.z * m.z, (fb.r1.x * m.x + fb.r1.y * m.y) + fb.r1.z * m.z,
                      (fb.r2.x * m.x + fb.r2.y * m.y) + fb.r2.z * m.z};
        f32 most = -3.4028235e38f;
        i32 support = -1;

        for (u32 j = 0; j < b.pointCount; j++) {
            const f32 s = dotS(b.points[j], dl);
            if (s > most) {  // COMISS, JBE
                most = s;
                support = i32(j);
            }
        }

        // (no support only for a NaN direction: the exe reads the point before B's first, and the
        // separation is NaN whichever it is)
        const Vec3 p = support < 0 ? Vec3{} : applyS(fb, b.points[support]);
        const f32 separation = dotS(p, n) - d;
        if (separation > 0.0f) return {separation, i32(i)};
        if (separation > best.separation) best = {separation, i32(i)};
    }

    return best;
}

// 0x922610 (the edge pairs left out: CollideTriangle.h)
SatResult querySatS(const Frame& fa, const Polytope& a, const Frame& fb, const Polytope& b) {
    const FaceQuery qa = queryFacesS(fa, a, fb, b);
    if (0.0f < qa.separation) return {3, qa.face, -1, qa.separation};
    const FaceQuery qb = queryFacesS(fb, b, fa, a);
    if (!(qb.separation <= 0.0f)) return {3, -1, qb.face, qb.separation};
    if (qb.separation * 0.98f + 0.01f < qa.separation) return {0, qa.face, -1, qa.separation};

    return {1, -1, qb.face, qb.separation};
}

// 0x922270: A's face `ref` against B (as 0x894190, scalar)
u32 faceContactsS(Contact* out, u32 max, const Frame& fa, const Polytope& a, const Frame& fb, const Polytope& b,
                  u32 ref, bool reduce, bool swapped) {
    const PolytopeFace& face = a.faces[ref];
    const Vec3 m = face.normal;
    const Vec3 nw = rotateS(fa, m);
    const f32 dw = dotS(fa.t.xyz(), nw) + face.offset;

    // B's face most opposed to it (the first of equals)
    const Vec3 l{dotS(fb.r0.xyz(), nw), dotS(fb.r1.xyz(), nw), dotS(fb.r2.xyz(), nw)};
    u32 inc = 0;
    f32 least = dotS(b.faces[0].normal, l);

    for (u32 i = 1; i < b.faceCount; i++) {
        const f32 s = dotS(b.faces[i].normal, l);
        if (least > s) {
            least = s;
            inc = i;
        }
    }

    // 0x9217F0: the incident face's points in the world, their feature ids
    ClipPoint poly[kClipMax];
    u32 n = 0;
    {
        const PolytopeFace& f = b.faces[inc];
        for (u32 k = 0; k < f.count; k++) {
            const Vec3 p = applyS(fb, b.points[b.indices[f.first + k]]);
            poly[n++] = {p.x, p.y, p.z,
                         ((((k & 0x3F) | (((swapped ? 4u : 0u) + 2u) << 6)) << 12 | (inc & 0xFFF)) << 12) |
                             (ref & 0xFFF)};
        }
    }

    // 0x9215A0: the side planes of A's face
    ClipPlane planes[kClipMax];
    u32 planeCount = 0;
    {
        Vec3 prev = a.points[a.indices[face.first + face.count - 1]];
        for (u32 k = 0; k < face.count; k++) {
            const Vec3 cur = a.points[a.indices[face.first + k]];
            const Vec3 e{cur.x - prev.x, cur.y - prev.y, cur.z - prev.z};
            Vec3 c{e.y * m.z - e.z * m.y, e.z * m.x - e.x * m.z, e.x * m.y - e.y * m.x};
            const f32 kk = 1.0f / std::sqrt((c.y * c.y + c.x * c.x) + c.z * c.z);

            c = {c.x * kk, c.y * kk, c.z * kk};
            const Vec3 cw = rotateS(fa, c);
            planes[planeCount++] = {cw, ((fa.t.x * cw.x + fa.t.y * cw.y) + fa.t.z * cw.z) + dotS(c, prev)};
            prev = cur;
        }
    }

    n = clipPolygon(poly, n, planes, planeCount);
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

u32 collideTriangleHull(const Polytope& hull, const Frame& frame, Vec3 a, Vec3 b, Vec3 c, Contact* out, u32 max,
                        bool reduce, bool /*edges*/) {
    // 0x922790: the triangle's normal (b − a) × (c − a) normalised, its two faces
    Vec3 n{(c.z - a.z) * (b.y - a.y) - (c.y - a.y) * (b.z - a.z), (c.x - a.x) * (b.z - a.z) - (c.z - a.z) * (b.x - a.x),
           (c.y - a.y) * (b.x - a.x) - (c.x - a.x) * (b.y - a.y)};
    const f32 k = 1.0f / std::sqrt((n.y * n.y + n.x * n.x) + n.z * n.z);

    n = {n.x * k, n.y * k, n.z * k};
    const Vec3 m{-n.x, -n.y, -n.z};
    const Vec3 triPoints[3] = {a, b, c};
    const PolytopeFace triFaces[2] = {{n, (a.y * n.y + a.x * n.x) + a.z * n.z, 3, 0},
                                      {m, (m.y * a.y + m.x * a.x) + m.z * a.z, 3, 3}};
    const Polytope tri{triPoints, triFaces, kTriangleEdges, kTriangleIndices, 3, 2, 3};
    const Frame identity;
    const SatResult axis = querySatS(frame, hull, identity, tri);

    // 0x921940
    switch (axis.type) {
        case 0:
            return faceContactsS(out, max, frame, hull, identity, tri, u32(axis.a), reduce, false);
        case 1:
            return faceContactsS(out, max, identity, tri, frame, hull, u32(axis.b), reduce, true);
        default:
            return 0;
    }
}

u32 collideTriangleSphere(V4 centre, f32 radius, V4 a, V4 b, V4 c, const Frame& mesh, u32 key, Contact& out) {
    const V4 q = closestPointOnTriangle(centre, a, b, c);
    const V4 d = centre - q;
    const V4 dist2 = dot4(d, d);
    const f32 r2 = radius * radius;

    if (r2 < dist2.x && r2 < dist2.y && r2 < dist2.z) return 0;

    // The direction from the triangle to the centre, or the face's normal when the centre is on it
    const V4 face = cross4(b - c, c - a);
    V4 n = selectLess(-dist2, V4::splat(0.0f), d, face);
    n = (V4::splat(1.0f) / sqrt4(dot4(n, n))) * n;
    const V4 e = centre - n * V4::splat(radius);  // the sphere's deepest point
    const V4 gap = e - q;
    const f32 depth = sqrt4(dot4(gap, gap)).x;

    out.normal = mulRows(mesh.rotation(), n).xyz();
    out.separation = -depth;
    out.pointA = mesh.apply(q).xyz();
    out.featureId = 0;
    out.pointB = mesh.apply(e).xyz();
    out.key = key;

    return 1;
}

V4 closestPointOnTriangle(V4 p, V4 a, V4 b, V4 c) {
    const V4 ab = b - a, ac = c - a, bc = c - b;
    const V4 ap = a - p, bp = b - p, cp = c - p;  // the vertices relative to p
    const f32 d1 = -dot3(ap, ab);                  // (p − a)·ab
    const f32 e3 = dot3(bp, ab);                   // (b − p)·ab
    const f32 d2 = -dot3(ap, ac);                  // (p − a)·ac
    const f32 e6 = dot3(cp, ac);                   // (c − p)·ac

    if (d1 <= 0.0f && d2 <= 0.0f) return a;
    const f32 e1 = -dot3(bp, bc);  // (p − b)·bc
    const f32 e2 = dot3(cp, bc);   // (c − p)·bc
    if (e3 <= 0.0f && e1 <= 0.0f) return b;
    if (e6 <= 0.0f && e2 <= 0.0f) return c;
    const V4 n = cross4(ab, ac);
    const f32 vc = dot3(cross4(ap, bp), n);
    if (vc <= 0.0f && 0.0f <= d1 && 0.0f <= e3) return a + (ab * V4::splat(d1)) / V4::splat(e3 + d1);
    const f32 va = dot3(cross4(bp, cp), n);
    if (va <= 0.0f && 0.0f <= e1 && 0.0f <= e2) return b + (bc * V4::splat(e1)) / V4::splat(e2 + e1);
    const f32 vb = dot3(cross4(cp, ap), n);
    if (vb <= 0.0f && 0.0f <= d2 && 0.0f <= e6) return a + (ac * V4::splat(d2)) / V4::splat(e6 + d2);

    // The face: a, b and c weighed by va, vb and the rest of 1
    const V4 inv = (V4::splat(1.0f) / V4::splat((va + vb) + vc)).masked();
    const V4 v = V4::splat(va) * inv, w = inv * V4::splat(vb);
    const V4 u = (V4::splat(1.0f) - v) - w;

    return (a * v + b * w) + c * u;
}

}  // namespace LyN::MotionLibrary
