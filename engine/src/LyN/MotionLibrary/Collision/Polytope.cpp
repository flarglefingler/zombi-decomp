#include "MotionLibrary/Collision/Polytope.h"

#include <cmath>
#include <bit>

#include "MotionLibrary/Collision/contact_reduction.h"

// Polytope (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   polytope_sat.cpp                   (no class of its own)
//   polygon_clip.cpp                   (no class of its own)
//   box_polytope.cpp                   (no class of its own)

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

u32 clipByPlane(ClipPoint* out, const ClipPoint* in, u32 n, const ClipPlane& plane) {
    // 0x90F9D0 (its output limit, the second argument, isn't read)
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

u32 clipPolygon(ClipPoint* poly, u32 n, const ClipPlane* planes, u32 planeCount) {
    // 0x90F920: the first plane into one buffer, the others alternating between two, the last back
    // into the polygon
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

u32 filterClipped(f32* sep, ClipPoint* poly, u32 n, const ClipPlane& plane, bool reduce) {
    // 0x90FDF0: the points on or below the plane and their separations
    const Vec3 nw = plane.n;
    const f32 dw = plane.d;
    u32 kept = 0;

    for (u32 i = 0; i < n; i++) {
        const ClipPoint p = poly[i];
        const f32 s = ((p.x * nw.x + -dw) + p.y * nw.y) + p.z * nw.z;
        if (std::bit_cast<i32>(s) < 1) {
            poly[kept] = p;
            sep[kept] = s;
            kept++;
        }
    }

    // 0x9102F0 (1e−4 at 0x38D1B717, squared): a point within it of an earlier one replaced by the
    // last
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

    return kept;
}

namespace {

constexpr u16 kBoxIndices[24] = {0, 1, 5, 4, 1, 2, 6, 5, 2, 3, 7, 6, 3, 0, 4, 7, 2, 1, 0, 3, 7, 4, 5, 6};
constexpr PolytopeEdge kBoxEdges[12] = {{4, 0, 3, 0}, {5, 1, 0, 1}, {6, 2, 1, 2}, {7, 3, 2, 3},
                                        {4, 5, 0, 5}, {5, 6, 1, 5}, {6, 7, 2, 5}, {7, 4, 3, 5},
                                        {0, 1, 0, 4}, {1, 2, 1, 4}, {2, 3, 2, 4}, {3, 0, 3, 4}};

}  // namespace

BoxPolytope::BoxPolytope(Vec3 h)
    : points{{h.x, -h.y, h.z}, {h.x, -h.y, -h.z}, {-h.x, -h.y, -h.z}, {-h.x, -h.y, h.z},
             {h.x, h.y, h.z},  {h.x, h.y, -h.z},  {-h.x, h.y, -h.z},  {-h.x, h.y, h.z}},
      faces{{{1, 0, 0}, h.x, 4, 0},  {{0, 0, -1}, h.z, 4, 4},  {{-1, 0, 0}, h.x, 4, 8},
            {{0, 0, 1}, h.z, 4, 12}, {{0, -1, 0}, h.y, 4, 16}, {{0, 1, 0}, h.y, 4, 20}},
      polytope{points, faces, kBoxEdges, kBoxIndices, 8, 6, 12} {}

}  // namespace LyN::MotionLibrary
