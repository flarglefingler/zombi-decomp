#pragma once

#include <bit>

#include "Gear/Core/Types.h"
#include "MotionLibrary/v4.h"

// The library's GJK distance (docs/formats/motion_library.md 8.4), one routine per pair of
// supports with the same body: 0x899D40 box–segment, 0x89ED50 hull–point, 0x8A1220 hull–segment.
// A simplex of up to four points (A's support point, B's, their difference w = B − A and its weight
// λ) starting from the supports' first points; each step the direction from the simplex's first
// point, the supports along it (A's along −d, B's along d), a feature pair already among the
// points added last ends the search; the simplex solved by Voronoi regions (the newest point's
// only, gjk_simplex.cpp); the search ends when the closest point stops shortening (the step's
// simplex dropped), inside (four points), or after `maxIterations` steps. Every operation is a
// packed one, the dot products summed (y + x) + z.
namespace LyN::MotionLibrary {

struct GjkResult {
    V4 distance;  // +0: splat
    V4 onA;       // +0x10: the closest point on A
    V4 onB;       // +0x20: and on B (A's point when they overlap)
};

// A support point of the pair: A's feature and point, B's
struct GjkPoint {
    u32 featureA = 0, featureB = 0;
    V4 onA, onB;
};

namespace Gjk {

// A simplex point (0x50 bytes: +0 A's feature, +4 B's, +0x10 A's point, +0x20 B's, +0x30 their
// difference, +0x40 its weight)
struct Vertex {
    u32 featureA = 0, featureB = 0;
    V4 onA, onB;
    V4 w;       // onB − onA
    V4 lambda;  // splat
};

// The simplex (+0 the count, +0x10 the points; 0x8CFF50 copies it whole)
struct Simplex {
    i32 count = 0;
    Vertex v[4];
};

inline constexpr f32 kDirectionEpsilon = std::bit_cast<f32>(0x28800000u);  // 0xCB2890: 2^-46
inline constexpr f32 kProgress = std::bit_cast<f32>(0x3F7FFFEFu);          // 0xCB28C0: 0.999999

// The simplex with its newest point solved by Voronoi regions (two, three or four points; the
// weights set, the points kept reordered and counted)
void solve(Simplex& s);

}  // namespace Gjk

// `support.first()` the first point, `support.along(d)` the furthest point along d
template <class Support>
GjkResult runGjk(const Support& support, i32 maxIterations) {
    using namespace Gjk;
    const V4 one = V4::splat(1.0f);  // 0xD25210
    Simplex s;
    s.count = 1;
    {
        const GjkPoint p = support.first();
        s.v[0] = {p.featureA, p.featureB, p.onA, p.onB, p.onB - p.onA, one};
    }

    f32 previous = dot3(s.v[0].w, s.v[0].w);
    i32 cacheCount = 0;  // the features of the points added last
    u32 cacheA[4] = {}, cacheB[4] = {};

    for (i32 iteration = 0; iteration < maxIterations;) {
        // the direction towards the origin from the simplex, its first point the reference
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
        const GjkPoint p = support.along(dir);
        bool seen = false;
        for (i32 i = 0; i < cacheCount; i++) {
            if (cacheA[i] == p.featureA && cacheB[i] == p.featureB) seen = true;
        }

        if (seen) break;
        const Simplex backup = s;
        s.v[s.count] = {p.featureA, p.featureB, p.onA, p.onB, p.onB - p.onA, one};
        s.count++;
        cacheCount = s.count;
        for (i32 i = 0; i < s.count; i++) {
            cacheA[i] = s.v[i].featureA;
            cacheB[i] = s.v[i].featureB;
        }

        solve(s);
        if (s.count == 4) break;  // the origin inside

        // the closest point, its length², the progress test (0.999999 of the last)
        V4 closest = s.v[0].w;
        if (s.count >= 2) {
            closest = s.v[0].w * s.v[0].lambda;
            for (i32 i = 1; i < s.count; i++) closest = s.v[i].lambda * s.v[i].w + closest;
        }

        const f32 length2 = dot3(closest, closest);
        if (kProgress * previous <= length2) {  // the last simplex back
            s = backup;
            break;
        }

        if (++iteration >= maxIterations) break;
        previous = length2;
    }

    // the closest points by the weights, their distance
    GjkResult out;
    if (s.count == 1) {
        out.onA = s.v[0].onA;
        out.onB = s.v[0].onB;
    } else if (s.count == 2 || s.count == 3) {
        out.onA = s.v[0].onA * s.v[0].lambda;
        for (i32 i = 1; i < s.count; i++) out.onA = s.v[i].lambda * s.v[i].onA + out.onA;
        out.onB = s.v[0].onB * s.v[0].lambda;
        for (i32 i = 1; i < s.count; i++) out.onB = s.v[i].lambda * s.v[i].onB + out.onB;
    } else if (s.count == 4) {
        V4 p = s.v[0].onA * s.v[0].lambda;
        for (i32 i = 1; i < 4; i++) p = s.v[i].lambda * s.v[i].onA + p;
        out.onA = p;
        out.onB = p;
    }

    const V4 d = out.onB - out.onA;  // 0x8D10A0
    out.distance = sqrt4(dot4(d, d));
    return out;
}

}  // namespace LyN::MotionLibrary
