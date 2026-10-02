#include "physics/capsule_cast.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace physics {

namespace {

f32 clamp01(f32 v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

// The closest point of triangle abc to p (the regions of the triangle's Voronoi diagram)
core::Vec3 pointTriangle(core::Vec3 p, core::Vec3 a, core::Vec3 b, core::Vec3 c) {
    const core::Vec3 ab = b - a, ac = c - a, ap = p - a;
    const f32 d1 = core::dot(ab, ap), d2 = core::dot(ac, ap);
    if (d1 <= 0.0f && d2 <= 0.0f) return a;
    const core::Vec3 bp = p - b;
    const f32 d3 = core::dot(ab, bp), d4 = core::dot(ac, bp);
    if (d3 >= 0.0f && d4 <= d3) return b;
    const f32 vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) return a + ab * (d1 / (d1 - d3));
    const core::Vec3 cp = p - c;
    const f32 d5 = core::dot(ab, cp), d6 = core::dot(ac, cp);
    if (d6 >= 0.0f && d5 <= d6) return c;
    const f32 vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) return a + ac * (d2 / (d2 - d6));
    const f32 va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) return b + (c - b) * ((d4 - d3) / ((d4 - d3) + (d5 - d6)));
    const f32 denom = 1.0f / (va + vb + vc);
    return a + ab * (vb * denom) + ac * (vc * denom);
}

f32 lengthOf(core::Vec3 v) { return std::sqrt(core::dot(v, v)); }

// The first time in 0..1 the convex distance f comes within `reach`
bool firstTime(const std::function<f32(f32)>& f, f32 reach, f32& time) {
    if (f(0.0f) <= reach) {
        time = 0.0f;
        return true;
    }
    // The minimum (golden-section search on the convex function)
    f32 lo = 0.0f, hi = 1.0f;
    const f32 g = 0.618034f;
    f32 x1 = hi - g * (hi - lo), x2 = lo + g * (hi - lo);
    f32 f1 = f(x1), f2 = f(x2);
    for (int i = 0; i < 48; i++) {
        if (f1 <= f2) {
            hi = x2;
            x2 = x1;
            f2 = f1;
            x1 = hi - g * (hi - lo);
            f1 = f(x1);
        } else {
            lo = x1;
            x1 = x2;
            f1 = f2;
            x2 = lo + g * (hi - lo);
            f2 = f(x2);
        }
    }
    f32 tMin = (lo + hi) * 0.5f;
    if (f(1.0f) < f(tMin)) tMin = 1.0f;
    if (f(tMin) > reach) return false;
    // The crossing, between the start (out of reach) and the minimum (within it)
    lo = 0.0f;
    hi = tMin;
    for (int i = 0; i < 48; i++) {
        const f32 m = (lo + hi) * 0.5f;
        if (f(m) <= reach)
            hi = m;
        else
            lo = m;
    }
    time = hi;
    return true;
}

}  // namespace

f32 zd_SegmentSegment(core::Vec3 p0, core::Vec3 p1, core::Vec3 q0, core::Vec3 q1, core::Vec3& cp, core::Vec3& cq) {
    const core::Vec3 d1 = p1 - p0, d2 = q1 - q0, r = p0 - q0;
    const f32 a = core::dot(d1, d1), e = core::dot(d2, d2), f = core::dot(d2, r);
    f32 s = 0.0f, t = 0.0f;
    const f32 eps = 1e-12f;
    if (a <= eps && e <= eps) {
        s = t = 0.0f;
    } else if (a <= eps) {
        s = 0.0f;
        t = clamp01(f / e);
    } else {
        const f32 c = core::dot(d1, r);
        if (e <= eps) {
            t = 0.0f;
            s = clamp01(-c / a);
        } else {
            const f32 b = core::dot(d1, d2);
            const f32 denom = a * e - b * b;
            s = denom != 0.0f ? clamp01((b * f - c * e) / denom) : 0.0f;
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = clamp01(-c / a);
            } else if (t > 1.0f) {
                t = 1.0f;
                s = clamp01((b - c) / a);
            }
        }
    }
    cp = p0 + d1 * s;
    cq = q0 + d2 * t;
    return lengthOf(cp - cq);
}

f32 zd_SegmentTriangle(core::Vec3 p0, core::Vec3 p1, core::Vec3 a, core::Vec3 b, core::Vec3 c, core::Vec3& cp,
                       core::Vec3& ct) {
    // Crossing the triangle's plane inside it: 0
    const core::Vec3 n = core::cross(b - a, c - a);
    const f32 s0 = core::dot(n, p0 - a), s1 = core::dot(n, p1 - a);
    if ((s0 <= 0.0f && s1 >= 0.0f) || (s0 >= 0.0f && s1 <= 0.0f)) {
        const f32 den = s0 - s1;
        const f32 u = den != 0.0f ? s0 / den : 0.0f;
        const core::Vec3 x = p0 + (p1 - p0) * u;
        if (core::dot(core::cross(b - a, x - a), n) >= 0.0f && core::dot(core::cross(c - b, x - b), n) >= 0.0f &&
            core::dot(core::cross(a - c, x - c), n) >= 0.0f) {
            cp = ct = x;
            return 0.0f;
        }
    }
    // Else the nearest of the ends against the triangle and the segment against its edges
    f32 best = 1e30f;
    auto consider = [&](core::Vec3 sp, core::Vec3 tp) {
        const f32 d = lengthOf(sp - tp);
        if (d < best) {
            best = d;
            cp = sp;
            ct = tp;
        }
    };
    consider(p0, pointTriangle(p0, a, b, c));
    consider(p1, pointTriangle(p1, a, b, c));
    const core::Vec3 edges[3][2] = {{a, b}, {b, c}, {c, a}};
    for (const auto& e : edges) {
        core::Vec3 sp, tp;
        zd_SegmentSegment(p0, p1, e[0], e[1], sp, tp);
        consider(sp, tp);
    }
    return best;
}

bool zd_SweepSegment(core::Vec3 p0, core::Vec3 p1, core::Vec3 delta, core::Vec3 q0, core::Vec3 q1, f32 reach,
                     zd_CapsuleContact& out) {
    auto f = [&](f32 t) {
        core::Vec3 cp, cq;
        return zd_SegmentSegment(p0 + delta * t, p1 + delta * t, q0, q1, cp, cq);
    };
    f32 time = 0;
    if (!firstTime(f, reach, time)) return false;
    out.time = time;
    zd_SegmentSegment(p0 + delta * time, p1 + delta * time, q0, q1, out.onCapsule, out.onTarget);
    return true;
}

bool zd_SweepTriangle(core::Vec3 p0, core::Vec3 p1, core::Vec3 delta, core::Vec3 a, core::Vec3 b, core::Vec3 c,
                      f32 reach, zd_CapsuleContact& out) {
    auto f = [&](f32 t) {
        core::Vec3 cp, ct;
        return zd_SegmentTriangle(p0 + delta * t, p1 + delta * t, a, b, c, cp, ct);
    };
    f32 time = 0;
    if (!firstTime(f, reach, time)) return false;
    out.time = time;
    zd_SegmentTriangle(p0 + delta * time, p1 + delta * time, a, b, c, out.onCapsule, out.onTarget);
    return true;
}

bool zd_RaySegment(core::Vec3 origin, core::Vec3 delta, core::Vec3 q0, core::Vec3 q1, f32 reach,
                   zd_CapsuleContact& out) {
    auto contact = [&](f32 t) {
        out.time = t;
        out.onCapsule = origin + delta * t;
        core::Vec3 cp;
        zd_SegmentSegment(out.onCapsule, out.onCapsule, q0, q1, cp, out.onTarget);
        return true;
    };
    // A ray that starts inside the shape doesn't hit it (the library's rays against a sphere, box
    // or hull, docs/formats/motion_library.md 9.3; [I] its ray–capsule isn't decoded: the same)
    core::Vec3 cp, cq;
    if (zd_SegmentSegment(origin, origin, q0, q1, cp, cq) < reach) return false;
    const f32 r2 = reach * reach, nn = core::dot(delta, delta);
    if (nn <= 0.0f) return false;
    f32 best = 2.0f;
    // The cylinder round q0q1, where the crossing projects inside the segment
    const core::Vec3 d = q1 - q0, m = origin - q0;
    const f32 dd = core::dot(d, d);
    if (0.0f < dd) {
        const f32 md = core::dot(m, d), nd = core::dot(delta, d), mn = core::dot(m, delta);
        const f32 a = dd * nn - nd * nd, b = dd * mn - nd * md, c = dd * (core::dot(m, m) - r2) - md * md;
        if (0.0f < a) {
            const f32 disc = b * b - a * c;
            if (0.0f <= disc) {
                const f32 t = (-b - std::sqrt(disc)) / a;
                const f32 s = md + t * nd;
                if (0.0f <= t && t <= 1.0f && 0.0f <= s && s <= dd) best = t;
            }
        }
    }
    // The end spheres
    for (const core::Vec3& centre : {q0, q1}) {
        const core::Vec3 k = origin - centre;
        const f32 b = core::dot(k, delta), c = core::dot(k, k) - r2;
        const f32 disc = b * b - nn * c;
        if (disc < 0.0f) continue;
        const f32 t = (-b - std::sqrt(disc)) / nn;
        if (0.0f <= t && t <= 1.0f && t < best) best = t;
    }
    if (1.0f < best) return false;
    return contact(best);
}

}  // namespace physics
