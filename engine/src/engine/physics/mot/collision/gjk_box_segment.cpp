#include "mot/collision/gjk_box_segment.h"

#include <bit>

namespace mot {

namespace {

constexpr f32 kDirectionEpsilon = std::bit_cast<f32>(0x28800000u);  // 0xCB2890: 2^-46
constexpr f32 kProgress = std::bit_cast<f32>(0x3F7FFFEFu);          // 0xCB28C0: 0.999999

// A simplex point (0x50 bytes in 0x899D40's frame: +0 the box's feature, +4 the segment's end,
// +0x10 the support point on the box, +0x20 on the segment, +0x30 their difference, +0x40 its
// weight)
struct Vertex {
    u32 boxFeature = 0;  // the corner's signs: 0x100 x, 0x10 y, 0x1 z negative
    u32 segmentEnd = 0;  // 0 or 1
    V4 onBox, onSegment;
    V4 w;       // onSegment − onBox
    V4 lambda;  // splat
};

// The simplex ([EBP−0x240]: +0 the count, +0x10 the points; 0x8CFF50 copies it whole)
struct Simplex {
    i32 count = 0;
    Vertex v[4];
};

const V4 kOne = V4::splat(1.0f);  // 0xD25210

// 0x8DF670: 1 / x, the w lane cleared
V4 reciprocal(f32 x) { return (kOne / V4::splat(x)).masked(); }

// 0x89BCE6: two points (the newest B): A's region, B's, or the segment between them
void solve2(Simplex& s) {
    const V4 a = s.v[0].w, b = s.v[1].w;
    const V4 ab = b - a;
    const f32 abB = dot3(ab, b);
    const f32 abA = -dot3(ab, a);
    const f32 abab = dot3(ab, ab);
    if (abA <= 0.0f) {
        s.count = 1;
        s.v[0].lambda = kOne;
        return;
    }
    if (abB <= 0.0f) {  // 0x89BDA7
        s.v[0] = s.v[1];
        s.v[0].lambda = kOne;
        s.count = 1;
        return;
    }
    const V4 inv = reciprocal(abab);  // 0x89BDD6
    s.v[0].lambda = V4::splat(abB) * inv;
    s.v[1].lambda = V4::splat(abA) * inv;
}

// 0x89B717: three points (the newest C): C's region, then the edges AB (without its ends'
// tests), BC, CA, else the triangle; the weights from the normal n = AB × AC and the origin's
// cross products
void solve3(Simplex& s) {
    const V4 a = s.v[0].w, b = s.v[1].w, c = s.v[2].w;
    const V4 ab = b - a;
    const f32 abB = dot3(ab, b), abA = -dot3(ab, a), abab = dot3(ab, ab);
    const V4 bc = c - b;
    const f32 bcC = dot3(bc, c), bcB = -dot3(bc, b), bcbc = dot3(bc, bc);
    const V4 ca = a - c;
    const f32 caA = dot3(ca, a), caC = -dot3(ca, c), caca = dot3(ca, ca);
    if (caC <= 0.0f && bcC <= 0.0f) {  // 0x89B95D
        s.v[0] = s.v[2];
        s.v[0].lambda = kOne;
        s.count = 1;
        return;
    }
    const V4 n = cross4(ab, c - a);  // 0x89B9C0
    const f32 wa = dot3(n, cross4(b, c));
    const f32 wb = dot3(n, cross4(c, a));
    const f32 wc = dot3(n, cross4(a, b));
    const f32 nn = dot3(n, n);
    if (wc <= 0.0f) {  // 0x89BAFC
        const V4 inv = reciprocal(abab);
        s.count = 2;
        s.v[0].lambda = V4::splat(abB) * inv;
        s.v[1].lambda = V4::splat(abA) * inv;
        return;
    }
    if (wa <= 0.0f && 0.0f < bcC && 0.0f < bcB) {  // 0x89BB77
        s.count = 2;
        s.v[0] = s.v[1];
        s.v[1] = s.v[2];
        const V4 inv = reciprocal(bcbc);
        s.v[0].lambda = V4::splat(bcC) * inv;
        s.v[1].lambda = V4::splat(bcB) * inv;
        return;
    }
    if (wb <= 0.0f && 0.0f < caA && 0.0f < caC) {  // 0x89BC27
        s.count = 2;
        s.v[1] = s.v[0];
        s.v[0] = s.v[2];
        const V4 inv = reciprocal(caca);
        s.v[0].lambda = V4::splat(caA) * inv;
        s.v[1].lambda = V4::splat(caC) * inv;
        return;
    }
    const V4 inv = reciprocal(nn);  // 0x89BCB2
    s.v[0].lambda = V4::splat(wa) * inv;
    s.v[1].lambda = V4::splat(wb) * inv;
    s.v[2].lambda = V4::splat(wc) * inv;
}

// 0x89A3AD: four points (the newest D): D's region, the edges AD, CD, BD, the faces ABC, ABD, ACD,
// BCD (each face's weights from its normal and the origin's cross products, the side away from
// the fourth point by the tetrahedron's signed volumes), else the inside (count 4: they overlap)
void solve4(Simplex& s) {
    const V4 a = s.v[0].w, b = s.v[1].w, c = s.v[2].w, d = s.v[3].w;
    const V4 ad = d - a;
    const f32 adD = dot3(ad, d), adA = -dot3(ad, a), adad = dot3(ad, ad);
    const V4 cd = d - c;
    const f32 cdD = dot3(cd, d), cdC = -dot3(cd, c), cdcd = dot3(cd, cd);
    const V4 db = b - d;
    const f32 dbB = dot3(db, b), dbD = -dot3(db, d), dbdb = dot3(db, db);
    if (adD <= 0.0f && cdD <= 0.0f && dbD <= 0.0f) {  // 0x89A628
        s.count = 1;
        s.v[0] = s.v[3];
        s.v[0].lambda = kOne;
        return;
    }
    // 0x89A657: the faces' normals and weights
    const V4 n0 = cross4(c - a, b - a);  // ABC
    const f32 abcA = dot3(n0, cross4(c, b)), abcC = dot3(n0, cross4(b, a)), abcB = dot3(n0, cross4(a, c));
    const f32 n0n0 = dot3(n0, n0);
    const V4 n1 = cross4(b - a, d - a);  // ABD
    const f32 abdA = dot3(n1, cross4(b, d)), abdB = dot3(n1, cross4(d, a)), abdD = dot3(n1, cross4(a, b));
    const f32 n1n1 = dot3(n1, n1);
    const V4 n2 = cross4(d - a, c - a);  // ACD
    const f32 acdA = dot3(n2, cross4(d, c)), acdD = dot3(n2, cross4(c, a)), acdC = dot3(n2, cross4(a, d));
    const f32 n2n2 = dot3(n2, n2);
    const V4 n3 = cross4(c - b, d - b);  // BCD
    const f32 bcdB = dot3(n3, cross4(c, d)), bcdC = dot3(n3, cross4(d, b)), bcdD = dot3(n3, cross4(b, c));
    const f32 n3n3 = dot3(n3, n3);
    if (acdC <= 0.0f && abdB <= 0.0f && 0.0f < adD && 0.0f < adA) {  // 0x89ABD4: AD
        s.v[1] = s.v[3];
        s.count = 2;
        const V4 inv = reciprocal(adad);
        s.v[0].lambda = V4::splat(adD) * inv;
        s.v[1].lambda = V4::splat(adA) * inv;
        return;
    }
    if (acdA <= 0.0f && bcdB <= 0.0f && 0.0f < cdD && 0.0f < cdC) {  // 0x89AC86: CD
        s.count = 2;
        s.v[0] = s.v[2];
        s.v[1] = s.v[3];
        const V4 inv = reciprocal(cdcd);
        s.v[0].lambda = V4::splat(cdD) * inv;
        s.v[1].lambda = V4::splat(cdC) * inv;
        return;
    }
    if (abdA <= 0.0f && bcdC <= 0.0f && 0.0f < dbB && 0.0f < dbD) {  // 0x89AD4E: BD (D first)
        s.count = 2;
        s.v[0] = s.v[3];
        const V4 inv = reciprocal(dbdb);
        s.v[0].lambda = V4::splat(dbB) * inv;
        s.v[1].lambda = inv * V4::splat(dbD);
        return;
    }
    // 0x89AE34: the signed volumes, turned positive by the tetrahedron's orientation
    const f32 volume = dot3(b - a, cross4(c - a, d - a));
    const f32 sign = volume < 0.0f ? -1.0f : 1.0f;
    const f32 volA = dot3(b, cross4(c, d)) * sign;
    const f32 volB = dot3(a, cross4(d, c)) * sign;
    const f32 volC = dot3(a, cross4(b, d)) * sign;
    const f32 volD = dot3(a, cross4(c, b)) * sign;
    const f32 vol = volume * sign;
    auto face = [&](f32 w0, f32 w1, f32 w2, f32 nn) {
        s.count = 3;
        const V4 inv = reciprocal(nn);
        s.v[0].lambda = V4::splat(w0) * inv;
        s.v[1].lambda = V4::splat(w1) * inv;
        s.v[2].lambda = V4::splat(w2) * inv;
    };
    if (volD <= 0.0f && 0.0f < abcA && 0.0f < abcC && 0.0f < abcB) {  // 0x89B1EB: ABC as A, C, B
        s.v[3] = s.v[1];
        s.v[1] = s.v[2];
        s.v[2] = s.v[3];
        face(abcA, abcC, abcB, n0n0);
        return;
    }
    if (volC <= 0.0f && 0.0f < abdA && 0.0f < abdB && 0.0f < abdD) {  // 0x89B357: ABD
        s.v[2] = s.v[3];
        face(abdA, abdB, abdD, n1n1);
        return;
    }
    if (volB <= 0.0f && 0.0f < acdA && 0.0f < acdD && 0.0f < acdC) {  // 0x89B487: ACD as A, D, C
        s.v[1] = s.v[3];
        face(acdA, acdD, acdC, n2n2);
        return;
    }
    if (volA <= 0.0f && 0.0f < bcdB && 0.0f < bcdC && 0.0f < bcdD) {  // 0x89B5B7: BCD
        s.v[0] = s.v[1];
        s.v[1] = s.v[2];
        s.v[2] = s.v[3];
        face(bcdB, bcdC, bcdD, n3n3);
        return;
    }
    const V4 inv = reciprocal(vol);  // 0x89B662
    s.v[0].lambda = V4::splat(volA) * inv;
    s.v[1].lambda = V4::splat(volB) * inv;
    s.v[2].lambda = V4::splat(volC) * inv;
    s.v[3].lambda = V4::splat(volD) * inv;
}

}  // namespace

GjkBoxSegmentResult gjkBoxSegment(const Frame& box, V4 he, const V4 segment[2], i32 maxIterations) {
    // 0x899D40: the first point: the box's corner (+, +, +) and the segment's first end
    Simplex s;
    s.count = 1;
    {
        Vertex& v = s.v[0];
        v.onBox = box.apply(V4{he.x, he.y, he.z, 0.0f});
        v.onSegment = segment[0];
        v.w = v.onSegment - v.onBox;
        v.lambda = kOne;
    }
    f32 previous = dot3(s.v[0].w, s.v[0].w);  // [EBP−0x450]
    i32 cacheCount = 0;                       // [EBP−0xF0]: the features added last
    u32 cacheFeature[4] = {}, cacheEnd[4] = {};
    for (i32 iteration = 0; iteration < maxIterations;) {
        // 0x899E83: the direction towards the origin from the simplex (its first point the
        // reference)
        const V4 r = s.v[0].w;
        V4 dir{};
        if (s.count == 1) {
            dir = -r;
        } else if (s.count == 2) {
            const V4 e = s.v[1].w - r;
            dir = cross4(cross4(e, -r), e);
        } else if (s.count == 3) {
            const V4 n = cross4(s.v[1].w - r, s.v[2].w - r);
            dir = dot3(r, n) < 0.0f ? n : -n;
        }
        if (dot3(dir, dir) < kDirectionEpsilon) break;
        // 0x899F88: the box's corner furthest along −dir (its signs in the box's frame), the
        // segment's end furthest along dir
        const V4 local = rowDots(box.rotation(), -dir);
        const f32 along = dot3(segment[1] - segment[0], dir);
        u32 feature = 0;
        if (local.x < 0.0f) feature = 0x100;
        if (local.z < 0.0f) feature |= 0x1;
        if (local.y < 0.0f) feature |= 0x10;
        const u32 end = 0.0f < along ? 1u : 0u;
        const V4 corner{feature & 0xF00 ? -he.x : he.x, feature & 0xF0 ? -he.y : he.y, feature & 0xF ? -he.z : he.z, 0.0f};
        const V4 onBox = box.apply(corner);
        const V4 onSegment = segment[end];
        // 0x89A2AA: a feature pair already added ends the search
        bool seen = false;
        for (i32 i = 0; i < cacheCount; i++) {
            if (cacheFeature[i] == feature && cacheEnd[i] == end) seen = true;
        }
        if (seen) break;
        const Simplex backup = s;  // [EBP−0xA10]
        Vertex& v = s.v[s.count];
        v.boxFeature = feature;
        v.segmentEnd = end;
        v.onBox = onBox;
        v.onSegment = onSegment;
        v.w = onSegment - onBox;
        v.lambda = kOne;
        s.count++;
        cacheCount = s.count;
        for (i32 i = 0; i < s.count; i++) {
            cacheFeature[i] = s.v[i].boxFeature;
            cacheEnd[i] = s.v[i].segmentEnd;
        }
        if (s.count == 2) solve2(s);
        else if (s.count == 3) solve3(s);
        else if (s.count == 4) solve4(s);
        if (s.count == 4) break;  // 0x89BC95: the origin inside
        // 0x89BDFB: the closest point, its length², the progress test (0.999999 of the last)
        V4 closest = s.v[0].w;
        if (s.count >= 2) {
            closest = s.v[0].w * s.v[0].lambda;
            for (i32 i = 1; i < s.count; i++) closest = s.v[i].lambda * s.v[i].w + closest;
        }
        const f32 length2 = dot3(closest, closest);
        if (kProgress * previous <= length2) {  // 0x89C0CB: the last simplex back
            s = backup;
            break;
        }
        if (++iteration >= maxIterations) break;
        previous = length2;
    }
    // 0x89C0DD: the closest points by the weights, their distance
    GjkBoxSegmentResult out;
    if (s.count == 1) {
        out.onBox = s.v[0].onBox;
        out.onSegment = s.v[0].onSegment;
    } else if (s.count == 2 || s.count == 3) {
        out.onBox = s.v[0].onBox * s.v[0].lambda;
        for (i32 i = 1; i < s.count; i++) out.onBox = s.v[i].lambda * s.v[i].onBox + out.onBox;
        out.onSegment = s.v[0].onSegment * s.v[0].lambda;
        for (i32 i = 1; i < s.count; i++) out.onSegment = s.v[i].lambda * s.v[i].onSegment + out.onSegment;
    } else if (s.count == 4) {
        V4 p = s.v[0].onBox * s.v[0].lambda;
        for (i32 i = 1; i < 4; i++) p = s.v[i].lambda * s.v[i].onBox + p;
        out.onBox = p;
        out.onSegment = p;
    }
    const V4 d = out.onSegment - out.onBox;  // 0x8D10A0
    out.distance = sqrt4(dot4(d, d));
    return out;
}

}  // namespace mot
