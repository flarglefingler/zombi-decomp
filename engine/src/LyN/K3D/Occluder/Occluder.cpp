#include "K3D/Occluder/Occluder.h"

#include <array>
#include <cmath>
#include <cstring>

#include "K3D/Occluder/OccluderFile.h"

// Occluder (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   occluder.cpp                       (no class of its own)
//   occlusion_view.cpp                 (no class of its own)

namespace LyN::K3D {

namespace {

constexpr f32 kFloatMax = 3.4028234663852886e+38f;  // DAT_00D303FC
constexpr f32 kEps = 9.99999974737875e-06f;         // DAT_00D30400

// 0x49CF00: the plane's value at a point, the products summed y, x, z, then w
f32 planeValue(const f32* plane, const f32* p) {
    return plane[1] * p[1] + plane[0] * p[0] + plane[2] * p[2] + plane[3];
}

// 0xB72980: the segment a-b cut at the plane (a point is outside when its value is above 0, 0xB72710
// interpolating); true when both ends are outside. The segment is cut in place.
bool clipSegment(const f32* plane, f32* s) {
    const f32 d0 = planeValue(plane, s);
    const f32 d1 = planeValue(plane, s + 3);
    if (0.0f < d0) {
        if (0.0f < d1) return true;
        const f32 t = d0 / (d0 - d1);
        s[0] = (s[3] - s[0]) * t + s[0];
        s[1] = (s[4] - s[1]) * t + s[1];
        s[2] = (s[5] - s[2]) * t + s[2];
    } else if (0.0f < d1) {
        const f32 t = d0 / (d0 - d1);
        s[3] = (s[3] - s[0]) * t + s[0];
        s[4] = (s[4] - s[1]) * t + s[1];
        s[5] = (s[5] - s[2]) * t + s[2];
    }

    return false;
}

// 0x4A3A40's normalisation of a 2D direction (sqrtps of the sum of squares, a zero length gives zero)
void unit2(f32& x, f32& y) {
    const f32 len = std::sqrt(x * x + y * y);
    if (len == 0.0f) {
        x = 0;
        y = 0;
    } else {
        const f32 inv = 1.0f / len;
        x = x * inv;
        y = inv * y;
    }
}

}  // namespace

Occluder Occluder::make(const std::vector<Gear::Vec3>& world) {
    // 0x4A5640: the points are welded again (0xB72F10) and boxed; the box reaches 1000 below the
    // lowest point
    Occluder o;
    o.points = convexHull(world, kPolygonWeld);
    o.stamp = 0;
    if (!o.points.empty()) {
        f32 minx = o.points[0].x, miny = o.points[0].y, minz = o.points[0].z;
        f32 maxx = minx, maxy = miny, maxz = minz;
        for (const Gear::Vec3& p : o.points) {
            f32 lx = p.x;
            if (0.0f <= p.x - minx) lx = minx;
            f32 ly = p.y;
            if (0.0f <= p.y - miny) ly = miny;
            f32 lz = p.z;
            if (0.0f <= p.z - minz) lz = minz;
            minx = lx;
            miny = ly;
            minz = lz;
            if (maxx - p.x < 0.0f) maxx = p.x;
            if (maxy - p.y < 0.0f) maxy = p.y;
            if (maxz - p.z < 0.0f) maxz = p.z;
        }

        const f32 cx = (maxx + minx) * 0.5f;
        const f32 cy = (maxy + miny) * 0.5f;
        const f32 cz = (maxz + (minz - 1000.0f)) * 0.5f;
        const f32 hx = maxx - cx;
        const f32 hy = maxy - cy;

        o.center[0] = cx;
        o.center[1] = cy;
        o.center[2] = cz;
        o.half[0] = hx;
        o.half[1] = hy;
        o.half[2] = maxz - cz;
        o.reach = std::sqrt(hx * hx + hy * hy) * 10.0f;
    }

    return o;
}

bool Occluder::touches(const OcclusionView& v, const f32* planes, u8 planeCount, u8 skip) const {
    // 0x4A5B70: the box (centre +0xC, half-sizes +0x18) against the near plane shifted by the occluder's
    // reach (or the far distance, if less), then against each plane of the volume from `skip`
    f32 f = v.farDistance;
    if (reach - v.farDistance < 0.0f) f = reach;
    f = f + center[0] * v.nearPlane[0] + center[1] * v.nearPlane[1] + center[2] * v.nearPlane[2] + v.nearPlane[3];
    if (0.0f <= f || -(std::fabs(half[1] * v.nearPlane[1]) + std::fabs(half[0] * v.nearPlane[0]) +
                       std::fabs(half[2] * v.nearPlane[2])) <= f) {
        for (const f32* p = planes + skip * 4; p < planes + planeCount * 4; p += 4) {
            const f32 d = p[0] * center[0] + p[1] * center[1] + p[2] * center[2] + p[3];
            if (0.0f < d && std::fabs(half[1] * p[1]) + std::fabs(p[0] * half[0]) + std::fabs(half[2] * p[2]) < d)
                return false;
        }

        return true;
    }

    return false;
}

bool Occluder::project(const OcclusionView& v) {
    // 0x4A4820
    left[0] = left[1] = left[2] = 0;
    right[0] = right[1] = right[2] = 0;
    leftProj[0] = kFloatMax;
    leftProj[1] = leftProj[2] = leftProj[3] = 0;
    rightProj[0] = -kFloatMax;
    rightProj[1] = rightProj[2] = rightProj[3] = 0;
    key = -kFloatMax;
    u32 inFront = 0;
    const f32* A = v.toClip;
    for (u16 i = 0; i < points.size(); i++) {
        const f32 x = points[i].x, y = points[i].y, z = points[i].z;
        const f32 w = A[3] * x + A[7] * y + A[11] * z + A[15];
        const f32 inv = 1.0f / w;
        const f32 pz = inv * (A[2] * x + A[6] * y + A[10] * z + A[14]);
        const f32 px = inv * (y * A[4] + A[0] * x + z * A[8] + A[12]);

        if (0.0f <= pz && pz <= 1.0f) {
            const f32 py = (A[1] * x + A[5] * y + A[9] * z + A[13]) * inv;
            inFront++;
            if (px < leftProj[0]) {
                leftProj[0] = px;
                leftProj[1] = py;
                leftProj[2] = pz;
                leftProj[3] = w;
                leftIndex = i;
            }

            if (rightProj[0] <= px && px != rightProj[0]) {
                rightProj[0] = px;
                rightProj[1] = py;
                rightProj[2] = pz;
                rightProj[3] = w;
                rightIndex = i;
            }

            const f32 nz = -pz;
            if (key <= nz && nz != key) key = nz;
        }
    }

    if (!points.empty() && inFront > 1 && leftProj[0] <= 1.0f && -1.0f <= rightProj[0]) {
        f32 fVar1 = leftProj[0];
        f32 fVar13 = rightProj[0];
        if (fVar1 < -1.0f) {
            const f32 fVar10 = rightProj[2];
            const f32 fVar9 = leftProj[2] - fVar10;
            f32 fVar11 = (fVar13 - -1.0f) / (fVar13 - fVar1);
            f32 local_c = fVar9 * fVar11 + fVar10;

            if (1.0f < local_c) {
                fVar11 = (1.0f - fVar10) / fVar9;
                local_c = fVar9 * fVar11 + fVar10;
            }

            fVar13 = rightProj[0];
            if (local_c < 0.0f) {
                fVar11 = -fVar10 / fVar9;
                local_c = fVar9 * fVar11 + fVar10;
            }

            const f32 nx = (fVar1 - fVar13) * fVar11 + fVar13;
            const f32 ny = (leftProj[1] - rightProj[1]) * fVar11 + rightProj[1];
            const f32 nw = 1.0f / ((1.0f / leftProj[3] - 1.0f / rightProj[3]) * fVar11 + 1.0f / rightProj[3]);

            leftProj[0] = nx;
            leftProj[1] = ny;
            leftProj[2] = local_c;
            leftProj[3] = nw;
        }

        if (1.0f < fVar13) {
            fVar13 = fVar13 - leftProj[0];
            const f32 fVar1b = leftProj[2];
            const f32 fVar10 = rightProj[2] - fVar1b;
            f32 fVar9 = (1.0f - leftProj[0]) / fVar13;
            f32 local_c = fVar9 * fVar10 + fVar1b;

            if (1.0f < local_c) {
                fVar9 = (1.0f - fVar1b) / fVar10;
                local_c = fVar9 * fVar10 + fVar1b;
            }

            if (local_c < 0.0f) {
                fVar9 = -fVar1b / fVar10;
                local_c = fVar9 * fVar10 + fVar1b;
            }

            const f32 nx = fVar13 * fVar9 + leftProj[0];
            const f32 ny = (rightProj[1] - leftProj[1]) * fVar9 + leftProj[1];
            const f32 nw = 1.0f / ((1.0f / rightProj[3] - 1.0f / leftProj[3]) * fVar9 + 1.0f / leftProj[3]);

            rightProj[0] = nx;
            rightProj[1] = ny;
            rightProj[2] = local_c;
            rightProj[3] = nw;
        }

        return true;
    }

    return false;
}

bool Occluder::buildPlanes(const OcclusionView& v) {
    // 0x4A4C80
    const f32* B = v.fromClip;
    f32 s = leftProj[3];
    f32 fVar8 = leftProj[1] * s;
    f32 fVar10 = leftProj[2] * s;
    f32 fVar6 = s * leftProj[0];

    left[0] = B[4] * fVar8 + B[0] * fVar6 + fVar10 * B[8] + B[12] * s;
    left[1] = B[5] * fVar8 + B[1] * fVar6 + B[9] * fVar10 + B[13] * s;
    left[2] = B[6] * fVar8 + B[2] * fVar6 + B[10] * fVar10 + B[14] * s;
    s = rightProj[3];
    const f32 fVar7 = s * rightProj[0];
    const f32 fVar9 = rightProj[1] * s;
    const f32 fVar11 = rightProj[2] * s;

    right[0] = B[0] * fVar7 + B[4] * fVar9 + B[8] * fVar11 + B[12] * s;
    right[1] = B[5] * fVar9 + B[1] * fVar7 + B[9] * fVar11 + B[13] * s;
    right[2] = B[6] * fVar9 + B[2] * fVar7 + B[10] * fVar11 + B[14] * s;

    f32 pos[3];  // the point the cameras' planes pass through (or L + the view direction for a parallel view)
    if (!v.orthographic) {
        // +0x34: through the eye and the left point; +0x44: the eye and the right one; +0x24: the extremes
        f32 dx = v.eye[1] - left[1];
        f32 dy = -(v.eye[0] - left[0]);
        plane[1][0] = dx;
        plane[1][1] = dy;
        plane[1][2] = 0;
        unit2(plane[1][0], plane[1][1]);
        plane[1][3] = -(plane[1][1] * left[1] + plane[1][0] * left[0]);

        dx = right[1] - v.eye[1];
        dy = -(right[0] - v.eye[0]);
        plane[2][0] = dx;
        plane[2][1] = dy;
        plane[2][2] = 0;
        unit2(plane[2][0], plane[2][1]);
        plane[2][3] = -(plane[2][1] * v.eye[1] + plane[2][0] * v.eye[0]);

        dx = right[1] - left[1];
        dy = -(right[0] - left[0]);
        plane[0][0] = dx;
        plane[0][1] = dy;
        plane[0][2] = 0;
        unit2(plane[0][0], plane[0][1]);
        pos[0] = v.eye[0];
        pos[1] = v.eye[1];
        pos[2] = v.eye[2];
    } else {
        // a parallel view: the "camera" is the left point moved along the view direction
        const f32 local_c = left[2] + v.direction[2];
        const f32 fStack_10 = left[1] + v.direction[1];
        const f32 local_14 = left[0] + v.direction[0];
        const f32 fVar3 = right[0] + v.direction[0];
        const f32 d7 = fStack_10 - left[1];
        const f32 fVar11b = right[1] + v.direction[1];
        const f32 d9 = -(local_14 - left[0]);

        plane[1][0] = d7;
        plane[1][1] = d9;
        plane[1][2] = 0;
        {
            const f32 len = std::sqrt(d9 * d9 + d7 * d7);
            if (len == 0.0f) {
                plane[1][0] = 0;
                plane[1][1] = 0;
            } else {
                const f32 inv = 1.0f / len;
                plane[1][0] = inv * d7;
                plane[1][1] = inv * d9;
            }
        }

        plane[1][3] = -(plane[1][1] * left[1] + plane[1][0] * left[0]);
        const f32 e7 = right[1] - fVar11b;
        const f32 e9 = -(right[0] - fVar3);
        plane[2][0] = e7;
        plane[2][1] = e9;
        plane[2][2] = 0;
        {
            const f32 len = std::sqrt(e9 * e9 + e7 * e7);
            if (len == 0.0f) {
                plane[2][0] = 0;
                plane[2][1] = 0;
            } else {
                plane[2][0] = (1.0f / len) * e7;
                plane[2][1] = (1.0f / len) * e9;
            }
        }

        plane[2][3] = -(fVar11b * plane[2][1] + fVar3 * plane[2][0]);
        const f32 g3 = right[1] - left[1];
        const f32 g9 = -(right[0] - left[0]);
        plane[0][0] = g3;
        plane[0][1] = g9;
        plane[0][2] = 0;
        {
            const f32 len = std::sqrt(g3 * g3 + g9 * g9);
            if (len == 0.0f) {
                plane[0][0] = 0;
                plane[0][1] = 0;
            } else {
                const f32 inv = 1.0f / len;
                plane[0][0] = inv * g3;
                plane[0][1] = inv * g9;
            }
        }

        pos[0] = local_14;
        pos[1] = fStack_10;
        pos[2] = local_c;
    }

    plane[0][3] = -(plane[0][1] * left[1] + plane[0][0] * left[0]);

    // +0x54: the plane through the left point, the eye (or the shifted point) and the right point (0xB72850)
    const PlaneEq pe =
        planeThrough3({left[0], left[1], left[2]}, {pos[0], pos[1], pos[2]}, {right[0], right[1], right[2]});
    plane[3][0] = pe.n[0];
    plane[3][1] = pe.n[1];
    plane[3][2] = pe.n[2];
    plane[3][3] = pe.d;
    planeCount = 4;

    return true;
}

bool Occluder::computeArea(const OcclusionView& v) {
    // 0x4A3A40
    const f32* C = v.viewProj;
    f32 S[6] = {left[0], left[1], left[2], left[0], left[1], left[2] - 100.0f};
    if (clipSegment(v.nearPlane, S)) return false;
    const f32 q0[3] = {S[0], S[1], S[2]};
    const f32 q1[3] = {S[3], S[4], S[5]};
    S[0] = right[0];
    S[1] = right[1];
    S[2] = right[2];
    S[3] = right[0];
    S[4] = right[1];
    S[5] = right[2] - 100.0f;
    if (clipSegment(v.nearPlane, S)) return false;
    const f32 q2[3] = {S[0], S[1], S[2]};
    const f32 q3[3] = {S[3], S[4], S[5]};

    // the four points in the render projection; q1 and q3 only for where their edges reach y = -1
    f32 inv = 1.0f / (C[3] * q0[0] + C[7] * q0[1] + C[11] * q0[2] + C[15]);
    f32 local_60 = (q0[1] * C[4] + C[0] * q0[0] + q0[2] * C[8] + C[12]) * inv;
    f32 local_5c = (C[5] * q0[1] + C[1] * q0[0] + C[9] * q0[2] + C[13]) * inv;
    f32 invB = 1.0f / (C[3] * q2[0] + C[7] * q2[1] + C[11] * q2[2] + C[15]);
    f32 local_58 = (C[4] * q2[1] + C[0] * q2[0] + C[8] * q2[2] + C[12]) * invB;
    f32 local_218_3 = (C[5] * q2[1] + C[1] * q2[0] + C[9] * q2[2] + C[13]) * invB;
    f32 invD = 1.0f / (C[3] * q3[0] + C[7] * q3[1] + C[11] * q3[2] + C[15]);
    const f32 local_40 = (C[4] * q3[1] + C[0] * q3[0] + q3[2] * C[8] + C[12]) * invD;
    const f32 fStack_3c = (C[5] * q3[1] + C[1] * q3[0] + C[9] * q3[2] + C[13]) * invD;
    const f32 fVar9 = 1.0f / (C[3] * q1[0] + C[7] * q1[1] + C[11] * q1[2] + C[15]);
    f32 fVar13 = ((local_40 - local_58) * (-1.0f - local_218_3)) / (fStack_3c - local_218_3) + local_58;
    f32 local_1f0 = (((C[4] * q1[1] + C[0] * q1[0] + C[8] * q1[2] + C[12]) * fVar9 - local_60) * (-1.0f - local_5c)) /
                        ((C[5] * q1[1] + C[1] * q1[0] + C[9] * q1[2] + C[13]) * fVar9 - local_5c) +
                    local_60;

    // planes dropped where the quad lies wholly off the screen
    auto swapPlane = [&](int a, int b) {
        for (int i = 0; i < 4; i++) std::swap(plane[a][i], plane[b][i]);
    };

    if (0.999f < local_5c && 0.999f < local_218_3) planeCount--;
    f32 auVar17 = local_5c;
    f32 auVar18 = fVar13;
    if (0.999f < local_58 && 0.999f < fVar13) {
        planeCount--;
        swapPlane(2, planeCount);
    }

    if (local_60 < -0.999f && local_1f0 < -0.999f) {
        planeCount--;
        swapPlane(1, planeCount);
    }

    // the quad's bottom edge is y = -1 (the strip reaches down 100 units)
    if (-1.0f <= local_5c) {
        if (local_218_3 < -1.0f) {
            const f32 d = local_218_3 - local_5c;
            local_218_3 = -1.0f;
            local_58 = (-1.0f - local_5c) / d + local_60;
            auVar18 = local_58;
        }
    } else {
        if (local_218_3 < -1.0f) return false;
        auVar17 = -1.0f;
        local_60 = (-1.0f - local_218_3) / (local_5c - local_218_3) + local_58;
        local_5c = -1.0f;
        local_1f0 = local_60;
    }

    // two triangles (A, B, Bbottom) and (A, Bbottom, Abottom), clipped to the [-1, 1] square
    std::array<std::array<f32, 6>, 64> tri{};
    tri[0] = {local_60, auVar17, local_58, local_218_3, auVar18, -1.0f};
    tri[1] = {local_60, auVar17, auVar18, -1.0f, local_1f0, -1.0f};
    int n = 2;
    for (int pass = 0; pass < 3; pass++) {
        // pass 0: x < -1, pass 1: x > 1, pass 2: y > 1 (the same walk with the axes and the side changed)
        const int ax = pass == 2 ? 1 : 0;   // the axis that is clipped
        const int ot = 1 - ax;              // the other axis
        const f32 edge = pass == 0 ? -1.0f : 1.0f;
        int limit = n;

        for (int idx = 0; idx < limit; idx++) {
            f32* t = tri[idx].data();
            for (int k = 0; k < 3; k++) {
                f32* cur = t + (k % 3) * 2;
                f32* next = t + ((k + 1) % 3) * 2;
                f32* prev = t + ((k + 2) % 3) * 2;
                const bool curOut = pass == 0 ? (cur[ax] <= -1.0f && cur[ax] != -1.0f) : (1.0f < cur[ax]);

                if (!curOut) continue;
                auto outside = [&](f32 val) { return pass == 0 ? val < -1.0f : 1.0f < val; };
                auto inside = [&](f32 val) { return pass == 0 ? -1.0f <= val : val <= 1.0f; };
                if (inside(next[ax]) && inside(prev[ax])) {
                    // the corner cut off: this triangle keeps the edge to next, a new one takes the rest
                    const f32 yPrev = ((cur[ot] - prev[ot]) * (edge - prev[ax])) / (cur[ax] - prev[ax]) + prev[ot];
                    const f32 yNext = ((cur[ot] - next[ot]) * (edge - next[ax])) / (cur[ax] - next[ax]) + next[ot];
                    cur[ax] = edge;
                    cur[ot] = yNext;
                    f32* nt = tri[n].data();
                    nt[ax] = edge;
                    nt[ot] = yNext;
                    nt[2] = prev[0];
                    nt[3] = prev[1];
                    nt[4 + ax] = edge;
                    nt[4 + ot] = yPrev;
                    n++;

                    break;
                }

                if (outside(next[ax])) {
                    if (inside(prev[ax])) {
                        const f32 curOt = ((cur[ot] - prev[ot]) * (edge - prev[ax])) / (cur[ax] - prev[ax]) + prev[ot];
                        const f32 nextOt =
                            ((next[ot] - prev[ot]) * (edge - prev[ax])) / (next[ax] - prev[ax]) + prev[ot];

                        cur[ax] = edge;
                        cur[ot] = curOt;
                        next[ax] = edge;
                        next[ot] = nextOt;

                        break;
                    }

                    if (outside(prev[ax])) {
                        // all three outside: the triangle goes (the last takes its place)
                        n--;
                        tri[idx] = tri[n];
                        if (n < limit) limit = n;
                        idx--;

                        break;
                    }
                }
            }
        }
    }

    f32 sum = 0;
    area = 0;
    for (int i = 0; i < n; i++) {
        const f32* p = tri[i].data();
        const f32 d19 = p[1] - p[5];
        const f32 d9 = p[1] - p[3];
        const f32 d14 = p[3] - p[5];
        const f32 d20 = p[0] - p[4];
        const f32 d13 = p[0] - p[2];
        f32 d15 = p[2] - p[4];

        d15 = d15 * d15;
        const f32 a = std::sqrt(d9 * d9 + d13 * d13);
        const f32 b = std::sqrt(d14 * d14 + d15);
        const f32 c = std::sqrt(d19 * d19 + d20 * d20);
        const f32 sp = (b + a + c) * 0.5f;
        const f32 sb = sp - b;

        sum = std::sqrt((sp - a) * sp * sb * (sp - c)) + sum;
    }

    area = sum;
    return kEps < area;
}

void matrixProduct(f32 r[16], const f32 a[16], const f32 b[16]) {
    // 0x478AA0 (this = dst, then the left and the right matrix): r = a * b, each element summed in the
    // order the routine does (they differ between elements)
    const f32 r12 = a[12] * b[0] + a[13] * b[4] + a[14] * b[8] + a[15] * b[12];
    const f32 r13 = a[12] * b[1] + a[13] * b[5] + a[14] * b[9] + a[15] * b[13];
    const f32 r1 = b[5] * a[1] + a[0] * b[1] + a[2] * b[9] + a[3] * b[13];
    const f32 r2 = b[2] * a[0] + b[6] * a[1] + b[10] * a[2] + b[14] * a[3];
    const f32 r3 = b[3] * a[0] + b[7] * a[1] + b[11] * a[2] + b[15] * a[3];
    const f32 r4 = b[0] * a[4] + b[4] * a[5] + b[8] * a[6] + a[7] * b[12];
    const f32 r5 = a[4] * b[1] + a[5] * b[5] + a[6] * b[9] + a[7] * b[13];
    const f32 r6 = a[4] * b[2] + a[5] * b[6] + a[6] * b[10] + a[7] * b[14];
    const f32 r7 = a[4] * b[3] + a[5] * b[7] + a[6] * b[11] + a[7] * b[15];
    const f32 r8 = a[8] * b[0] + a[9] * b[4] + a[10] * b[8] + a[11] * b[12];
    const f32 r9 = a[8] * b[1] + a[9] * b[5] + a[10] * b[9] + a[11] * b[13];
    const f32 r10 = a[8] * b[2] + a[9] * b[6] + a[10] * b[10] + a[11] * b[14];
    const f32 r0 = b[0] * a[0] + b[4] * a[1] + b[8] * a[2] + b[12] * a[3];
    const f32 r11 = a[8] * b[3] + a[9] * b[7] + a[10] * b[11] + a[11] * b[15];
    const f32 r14 = a[12] * b[2] + a[13] * b[6] + a[14] * b[10] + a[15] * b[14];
    const f32 r15 = a[12] * b[3] + a[13] * b[7] + a[14] * b[11] + a[15] * b[15];

    r[0] = r0;
    r[1] = r1;
    r[2] = r2;
    r[3] = r3;
    r[4] = r4;
    r[5] = r5;
    r[6] = r6;
    r[7] = r7;
    r[8] = r8;
    r[9] = r9;
    r[10] = r10;
    r[11] = r11;
    r[12] = r12;
    r[13] = r13;
    r[14] = r14;
    r[15] = r15;
}

void matrixRigidInverse(f32 d[16], const f32 s[16]) {
    // 0x478360: the rotation transposed, the translation turned by it
    d[0] = s[0];
    d[5] = s[5];
    d[10] = s[10];
    const f32 fVar1 = s[1];
    const f32 fVar2 = s[2];
    const f32 fVar3 = s[6];

    d[1] = s[4];
    d[2] = s[8];
    d[4] = fVar1;
    d[6] = s[9];
    d[8] = fVar2;
    d[9] = fVar3;
    const f32 fVar6 = -s[12];
    const f32 fVar4 = -s[13];
    const f32 fVar5 = -s[14];

    d[11] = 0.0f;
    d[7] = 0.0f;
    d[3] = 0.0f;
    d[15] = 1.0f;
    const f32 t12 = d[0] * fVar6 + fVar4 * fVar1 + fVar2 * fVar5;
    const f32 t13 = d[1] * fVar6 + fVar4 * d[5] + fVar3 * fVar5;
    d[12] = t12;
    d[13] = t13;
    d[14] = d[6] * fVar4 + fVar6 * d[2] + d[10] * fVar5;
}

void matrixInverse(f32 r[16], const f32 m[16]) {
    // 0x478470: cofactors; a zero determinant gives the identity (0x4791A0)
    const f32 fVar5 = m[11];
    const f32 fVar1 = m[15];
    const f32 fVar2 = m[14];
    f32 fVar3 = m[6];
    const f32 fVar11 = m[10] * fVar1 - fVar5 * fVar2;
    const f32 fVar9 = m[3];
    f32 fVar10 = m[7];
    const f32 fVar18 = fVar3 * fVar1 - fVar10 * fVar2;
    const f32 fVar19 = fVar3 * fVar5 - fVar10 * m[10];
    f32 fVar4 = m[2];
    const f32 fVar13 = fVar4 * fVar1 - fVar9 * fVar2;
    const f32 fVar14 = fVar4 * fVar5 - fVar9 * m[10];
    const f32 fVar15 = fVar4 * fVar10 - fVar9 * fVar3;
    const f32 fVar24 = m[9] * fVar1 - m[13] * fVar5;
    f32 fVar2b = m[5];
    const f32 fVar16 = fVar2b * fVar1 - m[13] * fVar10;
    const f32 fVar17 = fVar2b * fVar5 - m[9] * fVar10;
    f32 fVar3b = m[1];

    fVar4 = m[13];
    const f32 fVar20 = fVar3b * fVar1 - fVar4 * fVar9;
    const f32 fVar21 = fVar3b * fVar5 - m[9] * fVar9;
    const f32 fVar5b = m[10];
    const f32 fVar6 = fVar3b * fVar10 - fVar2b * fVar9;
    const f32 fVar1b = m[14];
    const f32 fVar12 = m[9] * fVar1b - fVar4 * fVar5b;
    const f32 fVar9b = m[6];
    const f32 fVar22 = fVar2b * fVar1b - fVar4 * fVar9b;
    const f32 fVar23 = fVar2b * fVar5b - m[9] * fVar9b;
    const f32 fVar10b = m[2];
    const f32 fVar7 = fVar3b * fVar1b - fVar4 * fVar10b;
    const f32 fVar1c = m[9];
    const f32 fVar8 = fVar3b * fVar5b - fVar1c * fVar10b;
    const f32 fVar9c = fVar3b * fVar9b - fVar2b * fVar10b;
    const f32 fVar10c = (fVar2b * fVar11 - fVar1c * fVar18) + fVar4 * fVar19;
    f32 det = ((fVar10c * m[0] - ((fVar3b * fVar11 - fVar1c * fVar13) + fVar4 * fVar14) * m[4]) +
               ((fVar3b * fVar18 - fVar2b * fVar13) + fVar4 * fVar15) * m[8]) -
              ((fVar3b * fVar19 - fVar2b * fVar14) + fVar1c * fVar15) * m[12];

    if (det == 0.0f) {
        const f32 identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        std::memcpy(r, identity, sizeof identity);
        return;
    }

    det = 1.0f / det;
    f32 o[16];
    o[0] = fVar10c * det;
    o[1] = -(((fVar11 * m[1] - m[9] * fVar13) + m[13] * fVar14) * det);
    o[2] = ((fVar18 * m[1] - m[5] * fVar13) + m[13] * fVar15) * det;
    o[3] = -(((fVar19 * m[1] - m[5] * fVar14) + m[9] * fVar15) * det);
    o[4] = -(((m[4] * fVar11 - fVar18 * m[8]) + m[12] * fVar19) * det);
    o[5] = ((m[0] * fVar11 - fVar13 * m[8]) + m[12] * fVar14) * det;
    o[6] = -(((m[0] * fVar18 - m[4] * fVar13) + m[12] * fVar15) * det);
    o[7] = ((m[0] * fVar19 - m[4] * fVar14) + fVar15 * m[8]) * det;
    o[8] = ((m[4] * fVar24 - fVar16 * m[8]) + m[12] * fVar17) * det;
    o[9] = -(((m[0] * fVar24 - fVar20 * m[8]) + m[12] * fVar21) * det);
    o[10] = ((m[0] * fVar16 - m[4] * fVar20) + m[12] * fVar6) * det;
    o[11] = -(((m[0] * fVar17 - m[4] * fVar21) + fVar6 * m[8]) * det);
    o[12] = -(((m[4] * fVar12 - fVar22 * m[8]) + m[12] * fVar23) * det);
    o[13] = ((m[0] * fVar12 - fVar7 * m[8]) + m[12] * fVar8) * det;
    o[14] = -(((m[0] * fVar22 - m[4] * fVar7) + m[12] * fVar9c) * det);
    o[15] = ((m[0] * fVar23 - m[4] * fVar8) + fVar9c * m[8]) * det;
    std::memcpy(r, o, sizeof o);
}

OcclusionView makeOcclusionView(const DeviceCamera& dev, const f32 nearPlane[4], f32 farDistance) {
    const f32* c = dev.cameraToWorld;
    const f32* P = dev.projection;

    // The camera turned about the vertical only (device +0x120 ...): rows right, up, forward, position
    f32 W[16];
    W[3] = c[3];   // +0x12C
    W[7] = c[7];   // +0x13C
    W[11] = c[11]; // +0x14C
    W[12] = c[12];
    W[13] = c[13];
    W[14] = c[14];
    W[15] = c[15];
    const f32 right = std::sqrt(c[1] * c[1] + c[0] * c[0]);
    if (right != 0.0f) {
        const f32 inv = 1.0f / right;
        W[0] = c[0] * inv;
        W[1] = c[1] * inv;
        W[2] = inv * 0.0f;
    } else {
        W[0] = W[1] = W[2] = 0;
    }

    W[4] = 0;
    W[5] = 0;
    W[6] = 1.0f;
    const f32 lean = std::sqrt(c[4] * c[4] + c[5] * c[5]);  // the up axis' x and y (+0x130, +0x134)
    const f32 forward = std::sqrt(c[9] * c[9] + c[8] * c[8]);
    if (forward != 0.0f) {
        const f32 inv = 1.0f / forward;
        W[8] = c[8] * inv;
        W[9] = c[9] * inv;
        W[10] = inv * 0.0f;
    } else {
        W[8] = W[9] = W[10] = 0;
    }

    f32 V[16];
    matrixRigidInverse(V, W);

    // The projection, narrowed: x scaled by the up axis' lean against the lens (not below 0.1) and 0.8,
    // the depth range fixed (z' = 1.01 z - 1.01 over w = z)
    f32 Pn[16];
    Pn[1] = P[1];
    Pn[2] = P[2];
    Pn[3] = P[3];
    Pn[4] = P[4];
    Pn[5] = P[5];
    Pn[6] = P[6];
    Pn[7] = P[7];
    Pn[8] = P[8];
    Pn[9] = P[9];
    Pn[11] = P[11];

    Pn[12] = P[12];
    Pn[13] = P[13];
    Pn[15] = P[15];
    f32 scale = c[6] - lean / P[5];  // +0x138 - lean / P11
    if (scale - 0.1f < 0.0f) scale = 0.1f;
    Pn[0] = scale * P[0] * 0.8f;
    Pn[10] = 1.0100f;   // 0x3F80A4AA
    Pn[14] = -1.0100f;  // 0xBF80A4AA
    {
        const u32 up = 0x3F80A4AAu, down = 0xBF80A4AAu;
        std::memcpy(&Pn[10], &up, 4);
        std::memcpy(&Pn[14], &down, 4);
    }

    f32 invP[16];
    matrixInverse(invP, Pn);
    OcclusionView v;
    matrixProduct(v.toClip, V, Pn);
    matrixProduct(v.fromClip, invP, W);
    std::memcpy(v.viewProj, dev.viewProj, sizeof v.viewProj);
    for (int i = 0; i < 4; i++) v.nearPlane[i] = nearPlane[i];
    v.farDistance = farDistance;
    v.orthographic = P[11] == 0.0f;
    v.direction[0] = c[8];
    v.direction[1] = c[9];
    v.direction[2] = c[10];
    v.eye[0] = c[12];
    v.eye[1] = c[13];
    v.eye[2] = c[14];

    return v;
}

OcclusionView occlusionViewForCamera(const f32 eye[3], const f32 right[3], const f32 up[3], const f32 forward[3],
                                     f32 fovY, f32 aspect, f32 zNear, f32 zFar, const f32 nearPlane[4],
                                     f32 farDistance) {
    DeviceCamera dev;
    f32* c = dev.cameraToWorld;
    for (int i = 0; i < 3; i++) {
        c[i] = right[i];
        c[4 + i] = up[i];
        c[8 + i] = forward[i];
        c[12 + i] = eye[i];
    }

    c[15] = 1.0f;
    const f32 ys = 1.0f / std::tan(fovY * 0.5f);
    f32* P = dev.projection;
    P[0] = ys / aspect;
    P[5] = ys;
    P[10] = zFar / (zFar - zNear);
    P[11] = 1.0f;
    P[14] = -zNear * zFar / (zFar - zNear);
    f32 view[16];
    matrixRigidInverse(view, c);
    matrixProduct(dev.viewProj, view, P);

    return makeOcclusionView(dev, nearPlane, farDistance);
}

}  // namespace LyN::K3D
