#include "MotionLibrary/Collision/collide_triangle_hull.h"

#include <cmath>

#include "MotionLibrary/Collision/polygon_clip.h"
#include "MotionLibrary/Collision/polytope_sat.h"

namespace LyN::MotionLibrary {

namespace {

// The triangle's faces' points and edges (0xCB27B0, 0xDB5914), as the box routine's
constexpr u16 kTriangleIndices[6] = {0, 1, 2, 2, 1, 0};
constexpr PolytopeEdge kTriangleEdges[3] = {{0, 1, 0, 1}, {1, 2, 0, 1}, {2, 0, 0, 1}};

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

// 0x922610 (the edge pairs left out: collide_triangle_hull.h)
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

}  // namespace LyN::MotionLibrary
