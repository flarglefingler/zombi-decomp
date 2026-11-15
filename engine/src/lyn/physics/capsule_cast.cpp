#include "physics/capsule_cast.h"

#include <algorithm>
#include <cmath>

namespace physics {

namespace {

f32 clamp01(f32 v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }

f32 lengthOf(core::Vec3 v) { return std::sqrt(core::dot(v, v)); }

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
