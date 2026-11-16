#include "MotionLibrary/Queries/contact_polytope.h"

#include <bit>

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kFloatMax = std::bit_cast<f32>(0x7F7FFFFFu);   // 0xCB2290 / 0xDB5A00
constexpr f32 kParallel = std::bit_cast<f32>(0x3727C5ACu);   // 0xCB28A0: 1e−5
constexpr u32 kFaceKey = 0xFFFF0000u;                        // the key the face routines give (+0x2C)

// The six directions the box routine walks (0xDB59A0 ...): +x, −x, +y, −y, +z, −z
const V4 kDirections[6] = {{1, 0, 0, 0}, {-1, 0, 0, 0}, {0, 1, 0, 0}, {0, -1, 0, 0}, {0, 0, 1, 0}, {0, 0, -1, 0}};

V4 flipSign(V4 v) { return -v; }  // XORPS with the sign mask

}  // namespace

BoxFace boxFace(V4 p, V4 he) {
    // 0x8D0970: q = |p| − he where above 0, else the largest float; the axis of the least q (a lane
    // wins over the next only when strictly less; the first of equals)
    const V4 a = abs4(p) - he;
    const V4 q = {0.0f < a.x ? a.x : kFloatMax, 0.0f < a.y ? a.y : kFloatMax, 0.0f < a.z ? a.z : kFloatMax,
                  0.0f < a.w ? a.w : kFloatMax};
    const bool yBelowX = q.y < q.x, zBelowX = q.z < q.x, zBelowY = q.z < q.y;
    u32 axis;

    if (yBelowX)
        axis = zBelowY ? 2 : 1;
    else
        axis = zBelowX ? 2 : 0;
    BoxFace f;
    const V4 unit = kDirections[axis * 2];

    // the sign: each lane, by 0 < p·axis, the axis or its negation
    const V4 pa = p * unit;
    f.normal = {0.0f < pa.x ? unit.x : -unit.x, 0.0f < pa.y ? unit.y : -unit.y, 0.0f < pa.z ? unit.z : -unit.z,
                0.0f < pa.w ? unit.w : -unit.w};
    for (u32 i = 0; i < 6; i++) {
        if ((i & 6) == axis * 2) continue;
        const V4 dir = kDirections[i];
        const V4 w = (he * dir) * dir;
        f.sides[f.count++] = {dir.x, dir.y, dir.z, w.hsumYXZ()};
    }

    return f;
}

V4 boxFacePlane(V4 n, V4 he) {
    const V4 t = (n * he) * n;
    return {n.x, n.y, n.z, t.z + (t.x + t.y)};
}

void sphereAgainstFace(const CastMotion& motion, V4 centre, const V4* sides, u32 count, V4 face, f32 radius,
                       std::vector<Contact>& out) {
    // 0x894450
    const V4 v = motion.dir.masked(), n = face.masked();
    const V4 denom = dot4(v, n);
    if (abs4(denom).x <= kParallel) return;
    const V4 t = (V4::splat(face.w) - dot4(centre, n)) / denom;
    if (t.x < radius) return;
    if (motion.length < t.x) return;
    const V4 hit = v * t + centre;
    for (u32 i = 0; i < count; i++) {
        const V4 s = dot4(sides[i].masked(), hit) - V4::splat(sides[i].w);
        if (0.0f < s.x) return;
    }

    Contact c;
    c.normal = v.xyz();
    c.separation = t.x - radius;
    const V4 r = V4::splat(radius);
    c.pointA = (r * v + centre).xyz();
    c.pointB = hit.xyz();
    out.push_back(c);
}

bool segmentAgainstFace(const CastMotion& motion, V4 p0, V4 p1, const V4* sides, u32 count, V4 face, f32 radius,
                        std::vector<Contact>& out) {
    // 0x894950: the segment through the side planes in turn (two buffers, each plane's survivors the
    // next one's input)
    V4 bufA[2] = {p0, p1}, bufB[2];
    V4 *cur = bufA, *next = bufB;
    u32 n = 2;

    for (u32 i = 0; i < count; i++) {
        const V4 pl = sides[i];
        const V4 nn = pl.masked();
        const V4 d = V4::splat(pl.w);

        if (n == 1) {
            const V4 s = dot4(nn, cur[0].masked()) - d;
            if (0.0f < s.x) {
                n = 0;
            } else {
                next[0] = cur[0];
                n = 1;
            }
        } else if (n == 2) {
            const V4 m0 = cur[0].masked(), m1 = cur[1].masked();
            const f32 a = (dot4(nn, m0) - d).x, b = (dot4(nn, m1) - d).x;
            u32 kept = 0;

            if (a <= 0.0f) next[kept++] = cur[0];
            if (b <= 0.0f) next[kept++] = cur[1];
            if (b * a < 0.0f) {
                // the crossing: p0 + (p1 − p0)·a / (a − b), its feature the outside point's
                const V4 t = V4::splat(a) / V4::splat(a - b);
                V4 x = t * (m1 - m0) + m0;
                x.w = 0.0f < a ? cur[0].w : cur[1].w;
                next[kept++] = x;
            }

            n = kept;
        }

        std::swap(cur, next);
    }

    if (n != 2) return false;

    // 0x8E0DA0: a contact for each end above the face plane by more than the radius
    const V4 fn = face.masked();
    const V4 nn = -fn;
    const V4 d = V4::splat(face.w);
    const V4 r = V4::splat(radius);
    bool added = false;

    for (u32 k = 0; k < 2; k++) {
        const V4 pk = cur[k].masked();
        const V4 s = dot4(pk, fn) - d;
        if (!(radius < s.x)) continue;
        Contact c;
        c.normal = nn.xyz();
        c.separation = (s - r).x;
        c.pointA = (r * nn + pk).xyz();
        c.pointB = (nn * s + pk).xyz();
        c.featureId = std::bit_cast<u32>(cur[k].w);
        c.key = kFaceKey;
        out.push_back(c);
        added = true;
        if (out.size() == motion.maxHits) break;
    }

    return added;
}

}  // namespace LyN::MotionLibrary
