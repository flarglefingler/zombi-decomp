#include "MotionLibrary/Collision/collide_box_box.h"

#include "MotionLibrary/Collision/polygon_clip.h"
#include "MotionLibrary/Shapes/shape_box.h"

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

}  // namespace LyN::MotionLibrary
