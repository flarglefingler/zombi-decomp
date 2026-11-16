#pragma once

#include <bit>

#include "MotionLibrary/math.h"
#include "MotionLibrary/Rotation.h"
#include "MotionLibrary/v4.h"

// 0x90FED0: four of `n` points kept: their centroid; the extremes along `normal`'s perpendicular
// (0x90A130, normalised) turned about it by 0.6456 rad (0x8E7FE0); then the extremes along the
// line those two span and across it (the first of equals winning each). The manifolds' reduction
// (0x909880, the contacts' points on A and the first contact's normal) and the convex face
// clipping's (0x90FC70, the clipped points and the reference face's normal) call it.
namespace LyN::MotionLibrary {

template <class Point>
void pickFour(u32 n, Point point, Vec3 normalIn, u32 out[4]) {
    V4 sum{0, 0, 0, 0}, num{0, 0, 0, 0};
    for (u32 i = 0; i < n; i++) {
        sum = sum + V4::from(point(i));
        num = num + V4::splat(1.0f);
    }

    const V4 centre = sum / num;
    const V4 normal = V4::from(normalIn);
    const V4 t = perpendicular(normal);
    const V4 u = (V4::splat(1.0f) / sqrt4(dot4(t, t))) * t;
    const Matrix3 turn = axisAngle(normalIn, std::bit_cast<f32>(0x3F2548D0u));  // 0.6456 rad
    const M34 rows{V4::from(turn.row[0]), V4::from(turn.row[1]), V4::from(turn.row[2])};
    const V4 dir = mulRows(rows, u);

    // The extremes along dir
    V4 lo = V4::splat(3.4028235e38f), hi = V4::splat(-3.4028235e38f);
    V4 loPoint{0, 0, 0, 0}, hiPoint{0, 0, 0, 0};
    for (u32 i = 0; i < n; i++) {
        const V4 p = V4::from(point(i));
        const V4 proj = dot4(p - centre, dir);
        if (0.0f <= (lo - proj).x) {
            lo = proj;
            loPoint = p;
        }

        if (0.0f <= (proj - hi).x) {
            hi = proj;
            hiPoint = p;
        }
    }

    // The extremes along the line between them and across it
    const V4 e = loPoint - hiPoint;
    const V4 f = cross4(normal, e);
    f32 minE = 3.4028235e38f, maxE = -3.4028235e38f, minF = 3.4028235e38f, maxF = -3.4028235e38f;

    out[0] = out[1] = out[2] = out[3] = 0;
    for (u32 i = 0; i < n; i++) {
        const V4 d = V4::from(point(i)) - centre;
        const f32 pe = dot3(d, e), pf = dot3(d, f);
        if (0.0f <= minE - pe) {
            minE = pe;
            out[0] = i;
        }

        if (0.0f <= pe - maxE) {
            maxE = pe;
            out[1] = i;
        }

        if (0.0f <= minF - pf) {
            minF = pf;
            out[2] = i;
        }

        if (0.0f <= pf - maxF) {
            maxF = pf;
            out[3] = i;
        }
    }
}

}  // namespace LyN::MotionLibrary
