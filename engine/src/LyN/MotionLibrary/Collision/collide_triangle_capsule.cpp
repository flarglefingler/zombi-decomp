#include "MotionLibrary/Collision/collide_triangle_capsule.h"

namespace LyN::MotionLibrary {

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

}  // namespace LyN::MotionLibrary
