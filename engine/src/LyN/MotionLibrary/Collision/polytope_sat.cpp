#include "MotionLibrary/Collision/polytope_sat.h"

#include <cmath>

namespace LyN::MotionLibrary {

namespace {

// A direction through a frame's rotation: (r0·v.x + r1·v.y) + r2·v.z per component (mulRows)
Vec3 rotate3(const Frame& f, Vec3 v) { return mulRows(f.rotation(), V4::from(v)).xyz(); }

// A point through a frame: ((r0·p.x + T) + r1·p.y) + r2·p.z per component (Frame::apply)
Vec3 apply3(const Frame& f, Vec3 p) { return f.apply(V4::from(p)).xyz(); }

// (a.y·b.y + a.x·b.x) + a.z·b.z
f32 dotYXZ3(Vec3 a, Vec3 b) { return (a.y * b.y + a.x * b.x) + a.z * b.z; }

}  // namespace

FaceQuery queryFaces(const Frame& fa, const Polytope& a, const Frame& fb, const Polytope& b) {
    // 0x8CC1F0
    FaceQuery best;
    for (u32 i = 0; i < a.faceCount; i++) {
        const PolytopeFace& face = a.faces[i];
        const Vec3 n = rotate3(fa, face.normal);
        const f32 d = ((fa.t.y * n.y + fa.t.x * n.x) + fa.t.z * n.z) + face.offset;
        const Vec3 m{-n.x, -n.y, -n.z};

        // The direction in B's frame: each of B's rows dotted with it
        const Vec3 dl{(m.y * fb.r0.y + m.x * fb.r0.x) + m.z * fb.r0.z, (m.y * fb.r1.y + m.x * fb.r1.x) + m.z * fb.r1.z,
                      (m.y * fb.r2.y + m.x * fb.r2.x) + m.z * fb.r2.z};
        f32 most = -3.4028235e38f;
        i32 support = -1;

        for (u32 j = 0; j < b.pointCount; j++) {
            const Vec3 v = b.points[j];
            const f32 s = (v.y * dl.y + v.x * dl.x) + v.z * dl.z;
            if (most < s) {
                most = s;
                support = i32(j);
            }
        }

        // No point beats −FLT_MAX only when the direction is NaN (a degenerate face's normal): the
        // exe reads the point before B's first (index −1, whatever lies there), and the
        // separation is NaN whichever it is; here the origin stands in
        const Vec3 p = support < 0 ? Vec3{} : apply3(fb, b.points[support]);
        const f32 separation = dotYXZ3(p, n) - d;
        if (0.0f < separation) return {separation, i32(i)};
        if (best.separation < separation) best = {separation, i32(i)};
    }

    return best;
}

EdgeQuery queryEdges(const Frame& fa, const Polytope& a, const Frame& fb, const Polytope& b) {
    // 0x8CBC80: A in B's frame (0x8DF2E0's inverse of B, then 0x88C560 and A's origin through it)
    const Vec3 nt{-fb.t.x, -fb.t.y, -fb.t.z};
    Frame inv;
    inv.r0 = {fb.r0.x, fb.r1.x, fb.r2.x, 0};
    inv.r1 = {fb.r0.y, fb.r1.y, fb.r2.y, 0};
    inv.r2 = {fb.r0.z, fb.r1.z, fb.r2.z, 0};
    inv.t = {(fb.r0.y * nt.y + fb.r0.x * nt.x) + fb.r0.z * nt.z, (fb.r1.y * nt.y + fb.r1.x * nt.x) + fb.r1.z * nt.z,
             (fb.r2.y * nt.y + fb.r2.x * nt.x) + fb.r2.z * nt.z, 0};
    Frame rel;
    const M34 r = mulBA(inv.rotation(), fa.rotation());
    rel.r0 = r.r0;
    rel.r1 = r.r1;
    rel.r2 = r.r2;
    const Vec3 at = apply3(inv, fa.t.xyz());
    rel.t = V4::from(at);
    EdgeQuery best;
    f32 most = -3.4028235e38f;
    for (u32 i = 0; i < a.edgeCount; i++) {
        const PolytopeEdge& ea = a.edges[i];
        const Vec3 na = rotate3(rel, a.faces[ea.f0].normal);
        const Vec3 nb = rotate3(rel, a.faces[ea.f1].normal);
        const Vec3 p0 = apply3(rel, a.points[ea.v0]);

        for (u32 j = 0; j < b.edgeCount; j++) {
            const PolytopeEdge& eb = b.edges[j];
            const Vec3 c = b.faces[eb.f0].normal;
            const Vec3 d = b.faces[eb.f1].normal;
            const Vec3 q0 = b.points[eb.v0];
            const Vec3 q1 = b.points[eb.v1];
            const Vec3 e{q0.x - q1.x, q0.y - q1.y, q0.z - q1.z};
            const f32 inv1 = 1.0f / std::sqrt((e.y * e.y + e.x * e.x) + e.z * e.z);
            const Vec3 en{inv1 * e.x, inv1 * e.y, inv1 * e.z};

            // The arcs: A's (−na, −nb) and B's (c, d), the test of 0x8CBC80's three products
            const Vec3 ma{-na.x, -na.y, -na.z}, mb{-nb.x, -nb.y, -nb.z};
            const Vec3 bxa{ma.z * mb.y - ma.y * mb.z, ma.x * mb.z - ma.z * mb.x, ma.y * mb.x - ma.x * mb.y};
            const f32 cba = (bxa.y * c.y + bxa.x * c.x) + bxa.z * c.z;
            const f32 dba = (bxa.y * d.y + bxa.x * d.x) + bxa.z * d.z;
            const f32 adc = (ma.y * en.y + ma.x * en.x) + ma.z * en.z;
            const f32 bdc = (mb.y * en.y + mb.x * en.x) + mb.z * en.z;

            if (!(1e-6f < cba * bdc)) continue;
            if (!(dba * cba < -1e-6f)) continue;
            if (!(adc * bdc < -1e-6f)) continue;

            // The axis: A's edge × B's (in B's frame), out of A
            const Vec3 p1 = apply3(rel, a.points[ea.v1]);
            const Vec3 ab{p0.x - p1.x, p0.y - p1.y, p0.z - p1.z};
            Vec3 n{e.z * ab.y - e.y * ab.z, e.x * ab.z - e.z * ab.x, e.y * ab.x - e.x * ab.y};
            const f32 len = std::sqrt((n.y * n.y + n.x * n.x) + n.z * n.z);
            f32 separation = -3.4028235e38f;

            if (!(len < 0.001f)) {
                n = {n.x / len, n.y / len, n.z / len};
                const f32 out = ((nb.y + na.y) * n.y + (nb.x + na.x) * n.x) + (nb.z + na.z) * n.z;
                if (out < 0.0f) n = {-n.x, -n.y, -n.z};
                separation = dotYXZ3(n, q0) - dotYXZ3(n, p0);
            }

            if (most < separation && separation < 0.0f) {
                most = separation;
                best = {separation, i32(i), i32(j)};
            }
        }
    }

    return best;
}

SatResult querySat(const Frame& fa, const Polytope& a, const Frame& fb, const Polytope& b, bool edges) {
    // 0x8B86B0 (0.98 at 0xC9D2B8, 0.01 at 0xD25080)
    const FaceQuery qa = queryFaces(fa, a, fb, b);
    if (0.0f < qa.separation) return {3, qa.face, -1, qa.separation};
    const FaceQuery qb = queryFaces(fb, b, fa, a);
    if (!(qb.separation <= 0.0f)) return {3, -1, qb.face, qb.separation};
    if (edges) {
        const EdgeQuery qe = queryEdges(fa, a, fb, b);
        if (qa.separation * 0.98f + 0.01f < qe.separation && qb.separation * 0.98f + 0.01f < qe.separation)
            return {2, qe.edgeA, qe.edgeB, qe.separation};
    }

    if (qb.separation * 0.98f + 0.01f < qa.separation) return {0, qa.face, -1, qa.separation};
    return {1, -1, qb.face, qb.separation};
}

}  // namespace LyN::MotionLibrary
