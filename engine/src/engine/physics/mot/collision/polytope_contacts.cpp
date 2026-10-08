#include "mot/collision/polytope_contacts.h"

#include <bit>
#include <cmath>

#include "mot/collision/contact_reduction.h"

namespace mot {

namespace {

// A point of a clipped polygon: its position and, in the w lane, a feature id (0x893A20)
struct ClipPoint {
    f32 x = 0, y = 0, z = 0;
    u32 w = 0;
};

constexpr u32 kClipMax = 0x80;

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

// 0x90F9D0: the polygon clipped by a plane (Sutherland–Hodgman; a distance within 1e−5 counts as
// 0, the inside the distances' sign bit clear), a crossing's point between the two and the feature
// id of the one outside
u32 clipByPlane(ClipPoint* out, const ClipPoint* in, u32 n, const ClipPlane& plane) {
    f32 dist[kClipMax];
    auto distance = [&](const ClipPoint& p) {
        f32 d = ((plane.d - p.x * plane.n.x) - p.y * plane.n.y) - p.z * plane.n.z;
        if (!(std::fabs(d) - 1e-5f >= 0.0f)) d = 0.0f;  // COMISS: a NaN too
        return d;
    };
    for (u32 i = 0; i < n; i++) dist[i] = distance(in[i]);
    auto signOf = [](f32 v) { return u32(std::bit_cast<i32>(v) >> 31); };
    u32 count = 0;
    u32 prevSign = signOf(dist[n - 1]);
    u32 prev = n - 1;
    for (u32 k = 0; k < n; k++) {
        const f32 dk = dist[k];
        const u32 sign = signOf(dk);
        if (sign != prevSign) {
            const f32 dp = dist[prev];
            const f32 inv = 1.0f / (dp - dk);
            const ClipPoint& a = in[prev];
            const ClipPoint& c = in[k];
            ClipPoint& o = out[count++];
            o.x = ((c.x - a.x) * dp) * inv + a.x;
            o.y = ((c.y - a.y) * dp) * inv + a.y;
            o.z = ((c.z - a.z) * dp) * inv + a.z;
            o.w = (a.w & prevSign) | (c.w & sign);
        }
        if (std::bit_cast<i32>(dk) > -1) out[count++] = in[k];
        prevSign = sign;
        prev = k;
    }
    return count;
}

// 0x90F920: the polygon clipped by each plane in turn (nothing once fewer than three points stay)
u32 clipPolygon(ClipPoint* poly, u32 n, const ClipPlane* planes, u32 planeCount) {
    ClipPoint bufA[kClipMax], bufB[kClipMax];
    u32 m = clipByPlane(bufA, poly, n, planes[0]);
    if (m < 3) return 0;
    ClipPoint* cur = bufA;
    ClipPoint* other = bufB;
    for (u32 p = 1; p + 1 < planeCount; p++) {
        m = clipByPlane(other, cur, m, planes[p]);
        if (m < 3) return 0;
        ClipPoint* t = cur;
        cur = other;
        other = t;
    }
    m = clipByPlane(poly, cur, m, planes[planeCount - 1]);
    return m < 3 ? 0 : m;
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
    // 0x90FDF0: the points on or below the plane and their separations
    f32 sep[kClipMax];
    u32 kept = 0;
    for (u32 i = 0; i < n; i++) {
        const ClipPoint& p = poly[i];
        const f32 s = ((p.x * nw.x + -dw) + p.y * nw.y) + p.z * nw.z;
        if (std::bit_cast<i32>(s) < 1) {
            poly[kept] = p;
            sep[kept] = s;
            kept++;
        }
    }
    // 0x9102F0: a point within 1e−4 of an earlier one replaced by the last
    const f32 eps = std::bit_cast<f32>(0x38D1B717u);
    for (u32 i = 0; i + 1 < kept; i++) {
        for (u32 j = i + 1; j < kept;) {
            const f32 dx = poly[i].x - poly[j].x, dy = poly[i].y - poly[j].y, dz = poly[i].z - poly[j].z;
            if (0.0f < ((eps * eps - dx * dx) - dy * dy) - dz * dz) {
                kept--;
                poly[j] = poly[kept];
                sep[j] = sep[kept];
                continue;
            }
            j++;
        }
    }
    // 0x90FED0: four kept
    if (reduce && 4 < kept) {
        u32 pick[4];
        pickFour(kept, [&](u32 i) { return Vec3{poly[i].x, poly[i].y, poly[i].z}; }, nw, pick);
        const ClipPoint p4[4] = {poly[pick[0]], poly[pick[1]], poly[pick[2]], poly[pick[3]]};
        const f32 s4[4] = {sep[pick[0]], sep[pick[1]], sep[pick[2]], sep[pick[3]]};
        for (u32 i = 0; i < 4; i++) {
            poly[i] = p4[i];
            sep[i] = s4[i];
        }
        kept = 4;
    }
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
        case 0: return faceContacts(out, max, fa, a, fb, b, u32(axis.a), reduce, false);
        case 1: return faceContacts(out, max, fb, b, fa, a, u32(axis.b), reduce, true);
        case 2: return edgeContact(out, max, fa, a, fb, b, axis);
        default: return 0;
    }
}

}  // namespace mot
