#include "MotionLibrary/Collision/gjk.h"

// The GJK's simplex solver (gjk.h), the same code in its three routines: 0x899D40 (two points at
// 0x89BCE6, three at 0x89B717, four at 0x89A3AD), 0x89ED50 (0x8A0AA7, 0x8A0526, 0x89F290) and
// 0x8A1220 (0x8A2FC7, 0x8A2A4F, 0x8A17CD). The addresses below are 0x899D40's.
namespace LyN::MotionLibrary::Gjk {

namespace {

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

void solve(Simplex& s) {
    if (s.count == 2)
        solve2(s);
    else if (s.count == 3)
        solve3(s);
    else if (s.count == 4)
        solve4(s);
}

}  // namespace LyN::MotionLibrary::Gjk
