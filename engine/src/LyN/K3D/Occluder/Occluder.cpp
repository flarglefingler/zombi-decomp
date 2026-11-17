#include "K3D/Occluder/Occluder.h"

#include <array>
#include <cmath>
#include <cstring>

#include "K3D/Occluder/OccluderFile.h"

// Occluder (source): the occluder entry and its per-view steps, then the view's matrices.
//   Occluder::make          0x4A5640: the welded polygon and the box about it
//   Occluder::touches       0x4A5B70: the box against the near plane and a volume's planes
//   Occluder::project       0x4A4820: the points through toClip, the extremes in x
//   Occluder::buildPlanes   0x4A4C80: the four planes from the extremes
//   Occluder::computeArea   0x4A3A40: the screen area of the part in view
//   matrixProduct, matrixRigidInverse, matrixInverse: 0x478AA0, 0x478360, 0x478470
//   makeOcclusionView       0x4A5860: the manager's matrices for a camera
// Was: occluder.cpp, occlusion_view.cpp. Specified in docs/formats/world.md (Occluders); this unit is built with
// -ffp-contract=off (scalar SSE, no fused multiply-adds, as the exe) and compared to the exe bit for bit by
// tools/occluder_golden.py.
//
// The single-letter names the exe's decompiled routines use, kept here as words: A, B, C = toClip, fromClip, viewProj
// of the view; W, V = the yaw-only camera and its rigid inverse; P = the device's projection, Pn the narrowed one;
// 0x478AA0 computes r = a * b (a the left matrix, b the right one), 0x478360 d = the rigid inverse of s, 0x478470
// r = the inverse of m.

namespace LyN::K3D {

namespace {

constexpr f32 kFloatMax = 3.4028234663852886e+38f;  // DAT_00D303FC
constexpr f32 kEps = 9.99999974737875e-06f;         // DAT_00D30400

// 0x4A5640: the box about the polygon reaches this far below the lowest point
constexpr f32 kBoxBelowLowest = 1000.0f;

// 0x4A5640: an occluder's reach is this many times the box's horizontal half diagonal
constexpr f32 kReachScale = 10.0f;

// 0x4A3A40: the extremes are dropped this many units to make the quad whose screen area is counted
constexpr f32 kStripDrop = 100.0f;

// 0x4A3A40: a corner of the quad beyond +-0.999 of the screen square drops the plane that the quad has no need of
constexpr f32 kOffScreenEdge = 0.999f;

// 0x4A3A40: the clipping works in a table of triangles of this size [I: the table size is the code's own]
constexpr int kMaxClippedTriangles = 64;

// 0x4A3A40: the quad is cut into two triangles to begin with, each clipped in three passes (x < -1, x > 1, y > 1)
constexpr int kInitialTriangles = 2;
constexpr int kClipPasses = 3;

// A triangle is three corners of two coordinates (x, y) in a row of six floats
constexpr int kTriangleCorners = 3;
constexpr int kCornerStride = 2;

// 0x4A5860: the narrowed projection's x scale (the lean against the lens, not below 0.1; then 0.8 of it)
constexpr f32 kMinXScale = 0.1f;
constexpr f32 kXScaleNarrowing = 0.8f;

// 0x4A5860: the fixed depth range of the narrowed projection (P22 and P32); the exe's own bits are set below
// (0x3F80A4AA reads 1.00503, the decimal spelling is the old comment's: the golden compares the bits)
constexpr f32 kDepthScale = 1.0100f;
constexpr f32 kDepthOffset = -1.0100f;
constexpr u32 kDepthScaleBits = 0x3F80A4AAu;
constexpr u32 kDepthOffsetBits = 0xBF80A4AAu;

// 0x49CF00: the plane's value at a point, the products summed y, x, z, then w
f32 planeValue(const f32* plane, const f32* point) {
    return plane[1] * point[1] + plane[0] * point[0] + plane[2] * point[2] + plane[3];
}

// 0xB72980: the segment a-b cut at the plane (a point is outside when its value is above 0, 0xB72710
// interpolating); true when both ends are outside. The segment is cut in place.
bool clipSegment(const f32* plane, f32* segment) {
    const f32 valueA = planeValue(plane, segment);
    const f32 valueB = planeValue(plane, segment + 3);
    if (0.0f < valueA) {
        if (0.0f < valueB) return true;
        const f32 t = valueA / (valueA - valueB);
        segment[0] = (segment[3] - segment[0]) * t + segment[0];
        segment[1] = (segment[4] - segment[1]) * t + segment[1];
        segment[2] = (segment[5] - segment[2]) * t + segment[2];
    } else if (0.0f < valueB) {
        const f32 t = valueA / (valueA - valueB);
        segment[3] = (segment[3] - segment[0]) * t + segment[0];
        segment[4] = (segment[4] - segment[1]) * t + segment[1];
        segment[5] = (segment[5] - segment[2]) * t + segment[2];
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
    Occluder occluder;
    occluder.points = convexHull(world, kPolygonWeld);
    occluder.stamp = 0;
    if (!occluder.points.empty()) {
        f32 minX = occluder.points[0].x;
        f32 minY = occluder.points[0].y;
        f32 minZ = occluder.points[0].z;
        f32 maxX = minX;
        f32 maxY = minY;
        f32 maxZ = minZ;

        for (const Gear::Vec3& point : occluder.points) {
            f32 lowX = point.x;
            if (0.0f <= point.x - minX) lowX = minX;
            f32 lowY = point.y;
            if (0.0f <= point.y - minY) lowY = minY;
            f32 lowZ = point.z;
            if (0.0f <= point.z - minZ) lowZ = minZ;
            minX = lowX;
            minY = lowY;
            minZ = lowZ;
            if (maxX - point.x < 0.0f) maxX = point.x;
            if (maxY - point.y < 0.0f) maxY = point.y;
            if (maxZ - point.z < 0.0f) maxZ = point.z;
        }

        const f32 centerX = (maxX + minX) * 0.5f;
        const f32 centerY = (maxY + minY) * 0.5f;
        const f32 centerZ = (maxZ + (minZ - kBoxBelowLowest)) * 0.5f;
        const f32 halfX = maxX - centerX;
        const f32 halfY = maxY - centerY;

        occluder.center[0] = centerX;
        occluder.center[1] = centerY;
        occluder.center[2] = centerZ;
        occluder.half[0] = halfX;
        occluder.half[1] = halfY;
        occluder.half[2] = maxZ - centerZ;
        occluder.reach = std::sqrt(halfX * halfX + halfY * halfY) * kReachScale;
    }

    return occluder;
}

bool Occluder::touches(const OcclusionView& view, const f32* planes, u8 volumePlaneCount, u8 skip) const {
    // 0x4A5B70: the box (centre +0xC, half-sizes +0x18) against the near plane shifted by the occluder's
    // reach (or the far distance, if less), then against each plane of the volume from `skip`
    f32 nearValue = view.farDistance;
    if (reach - view.farDistance < 0.0f) nearValue = reach;
    nearValue = nearValue + center[0] * view.nearPlane[0] + center[1] * view.nearPlane[1] +
                center[2] * view.nearPlane[2] + view.nearPlane[3];
    if (0.0f <= nearValue || -(std::fabs(half[1] * view.nearPlane[1]) + std::fabs(half[0] * view.nearPlane[0]) +
                               std::fabs(half[2] * view.nearPlane[2])) <= nearValue) {
        for (const f32* plane = planes + skip * 4; plane < planes + volumePlaneCount * 4; plane += 4) {
            const f32 distance = plane[0] * center[0] + plane[1] * center[1] + plane[2] * center[2] + plane[3];
            if (0.0f < distance &&
                std::fabs(half[1] * plane[1]) + std::fabs(plane[0] * half[0]) + std::fabs(half[2] * plane[2]) <
                    distance)
                return false;
        }

        return true;
    }

    return false;
}

// 0x4A4820 (the whole routine, one function as the exe's): projects every point through toClip, keeps the extremes in
// x among the points in front (depth 0..1) with the nearest depth as the key, then cuts the two extremes back into the
// square -1..1 in x along their segment (the two `if` blocks at the end: the left one beyond -1, the right beyond 1).
bool Occluder::project(const OcclusionView& view) {
    // 0x4A4820
    left[0] = left[1] = left[2] = 0;
    right[0] = right[1] = right[2] = 0;
    leftProj[0] = kFloatMax;
    leftProj[1] = leftProj[2] = leftProj[3] = 0;
    rightProj[0] = -kFloatMax;
    rightProj[1] = rightProj[2] = rightProj[3] = 0;
    key = -kFloatMax;
    u32 inFront = 0;
    const f32* toClip = view.toClip;
    for (u16 i = 0; i < points.size(); i++) {
        const f32 x = points[i].x;
        const f32 y = points[i].y;
        const f32 z = points[i].z;
        const f32 w = toClip[3] * x + toClip[7] * y + toClip[11] * z + toClip[15];
        const f32 inv = 1.0f / w;
        const f32 pz = inv * (toClip[2] * x + toClip[6] * y + toClip[10] * z + toClip[14]);
        const f32 px = inv * (y * toClip[4] + toClip[0] * x + z * toClip[8] + toClip[12]);

        if (0.0f <= pz && pz <= 1.0f) {
            const f32 py = (toClip[1] * x + toClip[5] * y + toClip[9] * z + toClip[13]) * inv;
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

            const f32 nearness = -pz;
            if (key <= nearness && nearness != key) key = nearness;
        }
    }

    if (!points.empty() && inFront > 1 && leftProj[0] <= 1.0f && -1.0f <= rightProj[0]) {
        f32 leftX = leftProj[0];
        f32 rightX = rightProj[0];
        if (leftX < -1.0f) {
            // the left extreme lies beyond x = -1: moved along its segment to the right one onto x = -1
            const f32 rightDepth = rightProj[2];
            const f32 depthSpan = leftProj[2] - rightDepth;
            f32 fraction = (rightX - -1.0f) / (rightX - leftX);
            f32 depth = depthSpan * fraction + rightDepth;

            if (1.0f < depth) {
                fraction = (1.0f - rightDepth) / depthSpan;
                depth = depthSpan * fraction + rightDepth;
            }

            rightX = rightProj[0];
            if (depth < 0.0f) {
                fraction = -rightDepth / depthSpan;
                depth = depthSpan * fraction + rightDepth;
            }

            const f32 newX = (leftX - rightX) * fraction + rightX;
            const f32 newY = (leftProj[1] - rightProj[1]) * fraction + rightProj[1];
            const f32 newW = 1.0f / ((1.0f / leftProj[3] - 1.0f / rightProj[3]) * fraction + 1.0f / rightProj[3]);

            leftProj[0] = newX;
            leftProj[1] = newY;
            leftProj[2] = depth;
            leftProj[3] = newW;
        }

        if (1.0f < rightX) {
            // the right extreme lies beyond x = 1: moved along its segment to the left one onto x = 1
            const f32 spanX = rightX - leftProj[0];
            const f32 leftDepth = leftProj[2];
            const f32 depthSpan = rightProj[2] - leftDepth;
            f32 fraction = (1.0f - leftProj[0]) / spanX;
            f32 depth = fraction * depthSpan + leftDepth;

            if (1.0f < depth) {
                fraction = (1.0f - leftDepth) / depthSpan;
                depth = fraction * depthSpan + leftDepth;
            }

            if (depth < 0.0f) {
                fraction = -leftDepth / depthSpan;
                depth = fraction * depthSpan + leftDepth;
            }

            const f32 newX = spanX * fraction + leftProj[0];
            const f32 newY = (rightProj[1] - leftProj[1]) * fraction + leftProj[1];
            const f32 newW = 1.0f / ((1.0f / rightProj[3] - 1.0f / leftProj[3]) * fraction + 1.0f / leftProj[3]);

            rightProj[0] = newX;
            rightProj[1] = newY;
            rightProj[2] = depth;
            rightProj[3] = newW;
        }

        return true;
    }

    return false;
}

// 0x4A4C80 (the whole routine, one function as the exe's): the two extremes back to the world through fromClip,
// then the planes of the view's cameras (+0x34 the eye and the left point, +0x44 the eye and the right
// one, +0x24 the extremes; a parallel view moves the point along the view direction) and the
// polygon's own plane (+0x54, 0xB72850).
bool Occluder::buildPlanes(const OcclusionView& view) {
    // 0x4A4C80
    const f32* fromClip = view.fromClip;
    f32 weight = leftProj[3];
    f32 leftYw = leftProj[1] * weight;
    f32 leftZw = leftProj[2] * weight;
    f32 leftXw = weight * leftProj[0];

    left[0] = fromClip[4] * leftYw + fromClip[0] * leftXw + leftZw * fromClip[8] + fromClip[12] * weight;
    left[1] = fromClip[5] * leftYw + fromClip[1] * leftXw + fromClip[9] * leftZw + fromClip[13] * weight;
    left[2] = fromClip[6] * leftYw + fromClip[2] * leftXw + fromClip[10] * leftZw + fromClip[14] * weight;
    weight = rightProj[3];
    const f32 rightXw = weight * rightProj[0];
    const f32 rightYw = rightProj[1] * weight;
    const f32 rightZw = rightProj[2] * weight;

    right[0] = fromClip[0] * rightXw + fromClip[4] * rightYw + fromClip[8] * rightZw + fromClip[12] * weight;
    right[1] = fromClip[5] * rightYw + fromClip[1] * rightXw + fromClip[9] * rightZw + fromClip[13] * weight;
    right[2] = fromClip[6] * rightYw + fromClip[2] * rightXw + fromClip[10] * rightZw + fromClip[14] * weight;

    f32 pos[3];  // the point the cameras' planes pass through (or L + the view direction for a parallel view)
    if (!view.orthographic) {
        // +0x34: through the eye and the left point; +0x44: the eye and the right one; +0x24: the extremes
        f32 dx = view.eye[1] - left[1];
        f32 dy = -(view.eye[0] - left[0]);
        plane[1][0] = dx;
        plane[1][1] = dy;
        plane[1][2] = 0;
        unit2(plane[1][0], plane[1][1]);
        plane[1][3] = -(plane[1][1] * left[1] + plane[1][0] * left[0]);

        dx = right[1] - view.eye[1];
        dy = -(right[0] - view.eye[0]);
        plane[2][0] = dx;
        plane[2][1] = dy;
        plane[2][2] = 0;
        unit2(plane[2][0], plane[2][1]);
        plane[2][3] = -(plane[2][1] * view.eye[1] + plane[2][0] * view.eye[0]);

        dx = right[1] - left[1];
        dy = -(right[0] - left[0]);
        plane[0][0] = dx;
        plane[0][1] = dy;
        plane[0][2] = 0;
        unit2(plane[0][0], plane[0][1]);
        pos[0] = view.eye[0];
        pos[1] = view.eye[1];
        pos[2] = view.eye[2];
    } else {
        // a parallel view: the "camera" is the left point moved along the view direction
        // (the three normalisations below are the exe's own, written out: their multiplications keep its shape)
        const f32 shiftedZ = left[2] + view.direction[2];
        const f32 shiftedY = left[1] + view.direction[1];
        const f32 shiftedX = left[0] + view.direction[0];
        const f32 rightShiftedX = right[0] + view.direction[0];
        const f32 leftDx = shiftedY - left[1];
        const f32 rightShiftedY = right[1] + view.direction[1];
        const f32 leftDy = -(shiftedX - left[0]);

        plane[1][0] = leftDx;
        plane[1][1] = leftDy;
        plane[1][2] = 0;
        {
            const f32 len = std::sqrt(leftDy * leftDy + leftDx * leftDx);
            if (len == 0.0f) {
                plane[1][0] = 0;
                plane[1][1] = 0;
            } else {
                const f32 inv = 1.0f / len;
                plane[1][0] = inv * leftDx;
                plane[1][1] = inv * leftDy;
            }
        }

        plane[1][3] = -(plane[1][1] * left[1] + plane[1][0] * left[0]);
        const f32 rightDx = right[1] - rightShiftedY;
        const f32 rightDy = -(right[0] - rightShiftedX);
        plane[2][0] = rightDx;
        plane[2][1] = rightDy;
        plane[2][2] = 0;
        {
            const f32 len = std::sqrt(rightDy * rightDy + rightDx * rightDx);
            if (len == 0.0f) {
                plane[2][0] = 0;
                plane[2][1] = 0;
            } else {
                plane[2][0] = (1.0f / len) * rightDx;
                plane[2][1] = (1.0f / len) * rightDy;
            }
        }

        plane[2][3] = -(rightShiftedY * plane[2][1] + rightShiftedX * plane[2][0]);
        const f32 strideDx = right[1] - left[1];
        const f32 strideDy = -(right[0] - left[0]);
        plane[0][0] = strideDx;
        plane[0][1] = strideDy;
        plane[0][2] = 0;
        {
            const f32 len = std::sqrt(strideDx * strideDx + strideDy * strideDy);
            if (len == 0.0f) {
                plane[0][0] = 0;
                plane[0][1] = 0;
            } else {
                const f32 inv = 1.0f / len;
                plane[0][0] = inv * strideDx;
                plane[0][1] = inv * strideDy;
            }
        }

        pos[0] = shiftedX;
        pos[1] = shiftedY;
        pos[2] = shiftedZ;
    }

    plane[0][3] = -(plane[0][1] * left[1] + plane[0][0] * left[0]);

    // +0x54: the plane through the left point, the eye (or the shifted point) and the right point (0xB72850)
    const PlaneEq polygonPlane =
        planeThrough3({left[0], left[1], left[2]}, {pos[0], pos[1], pos[2]}, {right[0], right[1], right[2]});
    plane[3][0] = polygonPlane.n[0];
    plane[3][1] = polygonPlane.n[1];
    plane[3][2] = polygonPlane.n[2];
    plane[3][3] = polygonPlane.d;
    planeCount = 4;

    return true;
}

// 0x4A3A40 (the whole routine, one function as the exe's): the extremes and their copies dropped 100 units, cut at the
// near plane (0xB72980), projected by the device's viewProj; planes dropped where the quad lies wholly off the screen;
// the quad as two triangles clipped to the square -1..1 (x < -1, x > 1, y > 1); the area is the sum of the triangles'
// areas by Heron's formula, and the occluder is dropped (false) when it is not above kEps.
bool Occluder::computeArea(const OcclusionView& view) {
    // 0x4A3A40
    const f32* viewProj = view.viewProj;
    f32 segment[6] = {left[0], left[1], left[2], left[0], left[1], left[2] - kStripDrop};
    if (clipSegment(view.nearPlane, segment)) return false;
    const f32 leftTop[3] = {segment[0], segment[1], segment[2]};
    const f32 leftBottom[3] = {segment[3], segment[4], segment[5]};
    segment[0] = right[0];
    segment[1] = right[1];
    segment[2] = right[2];
    segment[3] = right[0];
    segment[4] = right[1];
    segment[5] = right[2] - kStripDrop;
    if (clipSegment(view.nearPlane, segment)) return false;
    const f32 rightTop[3] = {segment[0], segment[1], segment[2]};
    const f32 rightBottom[3] = {segment[3], segment[4], segment[5]};

    // the four points in the render projection; leftBottom and rightBottom only for where their edges reach y = -1
    const f32 leftTopInvW =
        1.0f / (viewProj[3] * leftTop[0] + viewProj[7] * leftTop[1] + viewProj[11] * leftTop[2] + viewProj[15]);
    f32 leftTopX =
        (leftTop[1] * viewProj[4] + viewProj[0] * leftTop[0] + leftTop[2] * viewProj[8] + viewProj[12]) * leftTopInvW;
    f32 leftTopY =
        (viewProj[5] * leftTop[1] + viewProj[1] * leftTop[0] + viewProj[9] * leftTop[2] + viewProj[13]) * leftTopInvW;
    const f32 rightTopInvW =
        1.0f / (viewProj[3] * rightTop[0] + viewProj[7] * rightTop[1] + viewProj[11] * rightTop[2] + viewProj[15]);
    f32 rightTopX = (viewProj[4] * rightTop[1] + viewProj[0] * rightTop[0] + viewProj[8] * rightTop[2] + viewProj[12]) *
                    rightTopInvW;
    f32 rightTopY = (viewProj[5] * rightTop[1] + viewProj[1] * rightTop[0] + viewProj[9] * rightTop[2] + viewProj[13]) *
                    rightTopInvW;
    const f32 rightBottomInvW = 1.0f / (viewProj[3] * rightBottom[0] + viewProj[7] * rightBottom[1] +
                                        viewProj[11] * rightBottom[2] + viewProj[15]);
    const f32 rightBottomX =
        (viewProj[4] * rightBottom[1] + viewProj[0] * rightBottom[0] + rightBottom[2] * viewProj[8] + viewProj[12]) *
        rightBottomInvW;

    const f32 rightBottomY =
        (viewProj[5] * rightBottom[1] + viewProj[1] * rightBottom[0] + viewProj[9] * rightBottom[2] + viewProj[13]) *
        rightBottomInvW;
    const f32 leftBottomInvW = 1.0f / (viewProj[3] * leftBottom[0] + viewProj[7] * leftBottom[1] +
                                       viewProj[11] * leftBottom[2] + viewProj[15]);
    f32 rightEdgeX = ((rightBottomX - rightTopX) * (-1.0f - rightTopY)) / (rightBottomY - rightTopY) + rightTopX;
    f32 leftEdgeX =
        (((viewProj[4] * leftBottom[1] + viewProj[0] * leftBottom[0] + viewProj[8] * leftBottom[2] + viewProj[12]) *
              leftBottomInvW -
          leftTopX) *
         (-1.0f - leftTopY)) /
            ((viewProj[5] * leftBottom[1] + viewProj[1] * leftBottom[0] + viewProj[9] * leftBottom[2] + viewProj[13]) *
                 leftBottomInvW -
             leftTopY) +
        leftTopX;

    // planes dropped where the quad lies wholly off the screen
    auto swapPlane = [&](int first, int second) {
        for (int i = 0; i < 4; i++) std::swap(plane[first][i], plane[second][i]);
    };

    if (kOffScreenEdge < leftTopY && kOffScreenEdge < rightTopY) planeCount--;
    f32 triangleLeftY = leftTopY;
    f32 triangleRightBottomX = rightEdgeX;
    if (kOffScreenEdge < rightTopX && kOffScreenEdge < rightEdgeX) {
        planeCount--;
        swapPlane(2, planeCount);
    }

    if (leftTopX < -kOffScreenEdge && leftEdgeX < -kOffScreenEdge) {
        planeCount--;
        swapPlane(1, planeCount);
    }

    // the quad's bottom edge is y = -1 (the strip reaches down 100 units)
    if (-1.0f <= leftTopY) {
        if (rightTopY < -1.0f) {
            const f32 rightRise = rightTopY - leftTopY;
            rightTopY = -1.0f;
            rightTopX = (-1.0f - leftTopY) / rightRise + leftTopX;
            triangleRightBottomX = rightTopX;
        }
    } else {
        if (rightTopY < -1.0f) return false;
        triangleLeftY = -1.0f;
        leftTopX = (-1.0f - rightTopY) / (leftTopY - rightTopY) + rightTopX;
        leftTopY = -1.0f;
        leftEdgeX = leftTopX;
    }

    // two triangles (A, B, Bbottom) and (A, Bbottom, Abottom), clipped to the [-1, 1] square
    std::array<std::array<f32, 6>, kMaxClippedTriangles> triangles{};
    triangles[0] = {leftTopX, triangleLeftY, rightTopX, rightTopY, triangleRightBottomX, -1.0f};
    triangles[1] = {leftTopX, triangleLeftY, triangleRightBottomX, -1.0f, leftEdgeX, -1.0f};
    int triangleCount = kInitialTriangles;
    for (int pass = 0; pass < kClipPasses; pass++) {
        // pass 0: x < -1, pass 1: x > 1, pass 2: y > 1 (the same walk with the axes and the side changed)
        const int clipAxis = pass == 2 ? 1 : 0;  // the axis that is clipped
        const int otherAxis = 1 - clipAxis;      // the other axis
        const f32 edge = pass == 0 ? -1.0f : 1.0f;
        int limit = triangleCount;

        for (int index = 0; index < limit; index++) {
            f32* triangle = triangles[index].data();
            for (int k = 0; k < kTriangleCorners; k++) {
                f32* cur = triangle + (k % kTriangleCorners) * kCornerStride;
                f32* next = triangle + ((k + 1) % kTriangleCorners) * kCornerStride;
                f32* prev = triangle + ((k + 2) % kTriangleCorners) * kCornerStride;
                const bool curOut =
                    pass == 0 ? (cur[clipAxis] <= -1.0f && cur[clipAxis] != -1.0f) : (1.0f < cur[clipAxis]);

                if (!curOut) continue;
                auto outside = [&](f32 val) { return pass == 0 ? val < -1.0f : 1.0f < val; };
                auto inside = [&](f32 val) { return pass == 0 ? -1.0f <= val : val <= 1.0f; };
                if (inside(next[clipAxis]) && inside(prev[clipAxis])) {
                    // the corner cut off: this triangle keeps the edge to next, a new one takes the rest
                    const f32 prevOther = ((cur[otherAxis] - prev[otherAxis]) * (edge - prev[clipAxis])) /
                                              (cur[clipAxis] - prev[clipAxis]) +
                                          prev[otherAxis];
                    const f32 nextOther = ((cur[otherAxis] - next[otherAxis]) * (edge - next[clipAxis])) /
                                              (cur[clipAxis] - next[clipAxis]) +
                                          next[otherAxis];

                    cur[clipAxis] = edge;
                    cur[otherAxis] = nextOther;
                    f32* newTriangle = triangles[triangleCount].data();
                    newTriangle[clipAxis] = edge;
                    newTriangle[otherAxis] = nextOther;
                    newTriangle[2] = prev[0];
                    newTriangle[3] = prev[1];
                    newTriangle[4 + clipAxis] = edge;
                    newTriangle[4 + otherAxis] = prevOther;
                    triangleCount++;

                    break;
                }

                if (outside(next[clipAxis])) {
                    if (inside(prev[clipAxis])) {
                        const f32 curOther = ((cur[otherAxis] - prev[otherAxis]) * (edge - prev[clipAxis])) /
                                                 (cur[clipAxis] - prev[clipAxis]) +
                                             prev[otherAxis];
                        const f32 nextOther = ((next[otherAxis] - prev[otherAxis]) * (edge - prev[clipAxis])) /
                                                  (next[clipAxis] - prev[clipAxis]) +
                                              prev[otherAxis];

                        cur[clipAxis] = edge;
                        cur[otherAxis] = curOther;
                        next[clipAxis] = edge;
                        next[otherAxis] = nextOther;

                        break;
                    }

                    if (outside(prev[clipAxis])) {
                        // all three outside: the triangle goes (the last takes its place)
                        triangleCount--;
                        triangles[index] = triangles[triangleCount];
                        if (triangleCount < limit) limit = triangleCount;
                        index--;

                        break;
                    }
                }
            }
        }
    }

    // Heron's formula over the triangles: x0 y0 x1 y1 x2 y2 in a row of six
    f32 areaSum = 0;
    area = 0;
    for (int i = 0; i < triangleCount; i++) {
        const f32* corners = triangles[i].data();
        const f32 dy02 = corners[1] - corners[5];
        const f32 dy01 = corners[1] - corners[3];
        const f32 dy12 = corners[3] - corners[5];
        const f32 dx02 = corners[0] - corners[4];
        const f32 dx01 = corners[0] - corners[2];
        f32 dx12 = corners[2] - corners[4];

        dx12 = dx12 * dx12;
        const f32 sideA = std::sqrt(dy01 * dy01 + dx01 * dx01);
        const f32 sideB = std::sqrt(dy12 * dy12 + dx12);
        const f32 sideC = std::sqrt(dy02 * dy02 + dx02 * dx02);
        const f32 halfPerimeter = (sideB + sideA + sideC) * 0.5f;
        const f32 halfMinusB = halfPerimeter - sideB;

        areaSum = std::sqrt((halfPerimeter - sideA) * halfPerimeter * halfMinusB * (halfPerimeter - sideC)) + areaSum;
    }

    area = areaSum;
    return kEps < area;
}

void matrixProduct(f32 dst[16], const f32 a[16], const f32 b[16]) {
    // 0x478AA0 (this = dst, then the left and the right matrix): dst = a * b, each element summed in the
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

    dst[0] = r0;
    dst[1] = r1;
    dst[2] = r2;
    dst[3] = r3;
    dst[4] = r4;
    dst[5] = r5;
    dst[6] = r6;
    dst[7] = r7;
    dst[8] = r8;
    dst[9] = r9;
    dst[10] = r10;
    dst[11] = r11;
    dst[12] = r12;
    dst[13] = r13;
    dst[14] = r14;
    dst[15] = r15;
}

void matrixRigidInverse(f32 dst[16], const f32 src[16]) {
    // 0x478360: the rotation transposed, the translation turned by it
    dst[0] = src[0];
    dst[5] = src[5];
    dst[10] = src[10];
    const f32 src1 = src[1];
    const f32 src2 = src[2];
    const f32 src6 = src[6];

    dst[1] = src[4];
    dst[2] = src[8];
    dst[4] = src1;
    dst[6] = src[9];
    dst[8] = src2;
    dst[9] = src6;
    const f32 negX = -src[12];
    const f32 negY = -src[13];
    const f32 negZ = -src[14];

    dst[11] = 0.0f;
    dst[7] = 0.0f;
    dst[3] = 0.0f;
    dst[15] = 1.0f;
    const f32 translationX = dst[0] * negX + negY * src1 + src2 * negZ;
    const f32 translationY = dst[1] * negX + negY * dst[5] + src6 * negZ;
    dst[12] = translationX;
    dst[13] = translationY;
    dst[14] = dst[6] * negY + negX * dst[2] + dst[10] * negZ;
}

// 0x478470: the inverse by cofactors. `minorAB_CD` is the 2x2 minor of the rows A and B and the columns C and D of
// the matrix (m[row * 4 + column]); the first cofactor is `cofactor00`.
void matrixInverse(f32 dst[16], const f32 m[16]) {
    // 0x478470: cofactors; a zero determinant gives the identity (0x4791A0)
    const f32 m11 = m[11];
    const f32 m15 = m[15];
    const f32 m14 = m[14];
    const f32 m6 = m[6];
    const f32 minor23_23 = m[10] * m15 - m11 * m14;
    const f32 m3 = m[3];
    const f32 m7 = m[7];
    const f32 minor13_23 = m6 * m15 - m7 * m14;
    const f32 minor12_23 = m6 * m11 - m7 * m[10];
    const f32 m2 = m[2];
    const f32 minor03_23 = m2 * m15 - m3 * m14;
    const f32 minor02_23 = m2 * m11 - m3 * m[10];
    const f32 minor01_23 = m2 * m7 - m3 * m6;
    const f32 minor23_13 = m[9] * m15 - m[13] * m11;
    const f32 m5 = m[5];
    const f32 minor13_13 = m5 * m15 - m[13] * m7;
    const f32 minor12_13 = m5 * m11 - m[9] * m7;
    const f32 m1 = m[1];

    const f32 m13 = m[13];
    const f32 minor03_13 = m1 * m15 - m13 * m3;
    const f32 minor02_13 = m1 * m11 - m[9] * m3;
    const f32 m10 = m[10];
    const f32 minor01_13 = m1 * m7 - m5 * m3;
    const f32 minor23_12 = m[9] * m14 - m13 * m10;
    const f32 minor13_12 = m5 * m14 - m13 * m6;
    const f32 minor12_12 = m5 * m10 - m[9] * m6;
    const f32 minor03_12 = m1 * m14 - m13 * m2;
    const f32 m9 = m[9];
    const f32 minor02_12 = m1 * m10 - m9 * m2;
    const f32 minor01_12 = m1 * m6 - m5 * m2;
    const f32 cofactor00 = (m5 * minor23_23 - m9 * minor13_23) + m13 * minor12_23;
    f32 det = ((cofactor00 * m[0] - ((m1 * minor23_23 - m9 * minor03_23) + m13 * minor02_23) * m[4]) +
               ((m1 * minor13_23 - m5 * minor03_23) + m13 * minor01_23) * m[8]) -
              ((m1 * minor12_23 - m5 * minor02_23) + m9 * minor01_23) * m[12];

    if (det == 0.0f) {
        const f32 identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        std::memcpy(dst, identity, sizeof identity);
        return;
    }

    det = 1.0f / det;
    f32 inverse[16];
    inverse[0] = cofactor00 * det;
    inverse[1] = -(((minor23_23 * m[1] - m[9] * minor03_23) + m[13] * minor02_23) * det);
    inverse[2] = ((minor13_23 * m[1] - m[5] * minor03_23) + m[13] * minor01_23) * det;
    inverse[3] = -(((minor12_23 * m[1] - m[5] * minor02_23) + m[9] * minor01_23) * det);
    inverse[4] = -(((m[4] * minor23_23 - minor13_23 * m[8]) + m[12] * minor12_23) * det);
    inverse[5] = ((m[0] * minor23_23 - minor03_23 * m[8]) + m[12] * minor02_23) * det;
    inverse[6] = -(((m[0] * minor13_23 - m[4] * minor03_23) + m[12] * minor01_23) * det);
    inverse[7] = ((m[0] * minor12_23 - m[4] * minor02_23) + minor01_23 * m[8]) * det;
    inverse[8] = ((m[4] * minor23_13 - minor13_13 * m[8]) + m[12] * minor12_13) * det;
    inverse[9] = -(((m[0] * minor23_13 - minor03_13 * m[8]) + m[12] * minor02_13) * det);
    inverse[10] = ((m[0] * minor13_13 - m[4] * minor03_13) + m[12] * minor01_13) * det;
    inverse[11] = -(((m[0] * minor12_13 - m[4] * minor02_13) + minor01_13 * m[8]) * det);
    inverse[12] = -(((m[4] * minor23_12 - minor13_12 * m[8]) + m[12] * minor12_12) * det);
    inverse[13] = ((m[0] * minor23_12 - minor03_12 * m[8]) + m[12] * minor02_12) * det;
    inverse[14] = -(((m[0] * minor13_12 - m[4] * minor03_12) + m[12] * minor01_12) * det);
    inverse[15] = ((m[0] * minor12_12 - m[4] * minor02_12) + minor01_12 * m[8]) * det;
    std::memcpy(dst, inverse, sizeof inverse);
}

OcclusionView makeOcclusionView(const DeviceCamera& device, const f32 nearPlane[4], f32 farDistance) {
    const f32* camera = device.cameraToWorld;
    const f32* projection = device.projection;

    // The camera turned about the vertical only (device +0x120 ...): rows right, up, forward, position
    f32 yawOnly[16];
    yawOnly[3] = camera[3];    // +0x12C
    yawOnly[7] = camera[7];    // +0x13C
    yawOnly[11] = camera[11];  // +0x14C
    yawOnly[12] = camera[12];
    yawOnly[13] = camera[13];
    yawOnly[14] = camera[14];
    yawOnly[15] = camera[15];
    const f32 rightLength = std::sqrt(camera[1] * camera[1] + camera[0] * camera[0]);
    if (rightLength != 0.0f) {
        const f32 inv = 1.0f / rightLength;
        yawOnly[0] = camera[0] * inv;
        yawOnly[1] = camera[1] * inv;
        yawOnly[2] = inv * 0.0f;
    } else {
        yawOnly[0] = yawOnly[1] = yawOnly[2] = 0;
    }

    yawOnly[4] = 0;
    yawOnly[5] = 0;
    yawOnly[6] = 1.0f;
    const f32 lean = std::sqrt(camera[4] * camera[4] + camera[5] * camera[5]);  // the up axis' x and y (+0x130, +0x134)
    const f32 forwardLength = std::sqrt(camera[9] * camera[9] + camera[8] * camera[8]);
    if (forwardLength != 0.0f) {
        const f32 inv = 1.0f / forwardLength;
        yawOnly[8] = camera[8] * inv;
        yawOnly[9] = camera[9] * inv;
        yawOnly[10] = inv * 0.0f;
    } else {
        yawOnly[8] = yawOnly[9] = yawOnly[10] = 0;
    }

    f32 view[16];
    matrixRigidInverse(view, yawOnly);

    // The projection, narrowed: x scaled by the up axis' lean against the lens (not below 0.1) and 0.8,
    // the depth range fixed (z' = 1.01 z - 1.01 over w = z)
    f32 narrowed[16];
    narrowed[1] = projection[1];
    narrowed[2] = projection[2];
    narrowed[3] = projection[3];
    narrowed[4] = projection[4];
    narrowed[5] = projection[5];
    narrowed[6] = projection[6];
    narrowed[7] = projection[7];
    narrowed[8] = projection[8];
    narrowed[9] = projection[9];
    narrowed[11] = projection[11];

    narrowed[12] = projection[12];
    narrowed[13] = projection[13];
    narrowed[15] = projection[15];
    f32 xScale = camera[6] - lean / projection[5];  // +0x138 - lean / P11
    if (xScale - kMinXScale < 0.0f) xScale = kMinXScale;
    narrowed[0] = xScale * projection[0] * kXScaleNarrowing;
    narrowed[10] = kDepthScale;  // 0x3F80A4AA
    narrowed[14] = kDepthOffset;  // 0xBF80A4AA
    {
        const u32 depthScaleBits = kDepthScaleBits;
        const u32 depthOffsetBits = kDepthOffsetBits;
        std::memcpy(&narrowed[10], &depthScaleBits, sizeof(f32));
        std::memcpy(&narrowed[14], &depthOffsetBits, sizeof(f32));
    }

    f32 inverseNarrowed[16];
    matrixInverse(inverseNarrowed, narrowed);
    OcclusionView occlusion;
    matrixProduct(occlusion.toClip, view, narrowed);
    matrixProduct(occlusion.fromClip, inverseNarrowed, yawOnly);
    std::memcpy(occlusion.viewProj, device.viewProj, sizeof occlusion.viewProj);
    for (int i = 0; i < 4; i++) occlusion.nearPlane[i] = nearPlane[i];
    occlusion.farDistance = farDistance;
    occlusion.orthographic = projection[11] == 0.0f;
    occlusion.direction[0] = camera[8];
    occlusion.direction[1] = camera[9];
    occlusion.direction[2] = camera[10];
    occlusion.eye[0] = camera[12];
    occlusion.eye[1] = camera[13];
    occlusion.eye[2] = camera[14];

    return occlusion;
}

OcclusionView occlusionViewForCamera(const f32 eye[3], const f32 right[3], const f32 up[3], const f32 forward[3],
                                     f32 fovY, f32 aspect, f32 zNear, f32 zFar, const f32 nearPlane[4],
                                     f32 farDistance) {
    DeviceCamera device;
    f32* camera = device.cameraToWorld;
    for (int i = 0; i < 3; i++) {
        camera[i] = right[i];
        camera[4 + i] = up[i];
        camera[8 + i] = forward[i];
        camera[12 + i] = eye[i];
    }

    camera[15] = 1.0f;
    const f32 yScale = 1.0f / std::tan(fovY * 0.5f);
    f32* projection = device.projection;
    projection[0] = yScale / aspect;
    projection[5] = yScale;
    projection[10] = zFar / (zFar - zNear);
    projection[11] = 1.0f;
    projection[14] = -zNear * zFar / (zFar - zNear);
    f32 view[16];
    matrixRigidInverse(view, camera);
    matrixProduct(device.viewProj, view, projection);

    return makeOcclusionView(device, nearPlane, farDistance);
}

}  // namespace LyN::K3D
