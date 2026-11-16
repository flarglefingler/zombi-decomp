#include "MotionLibrary/Collision/polygon_clip.h"

#include <bit>
#include <cmath>

#include "MotionLibrary/Collision/contact_reduction.h"

namespace LyN::MotionLibrary {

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

}  // namespace LyN::MotionLibrary
