#include "K3D/SunCascades.h"

#include <cmath>
#include <vector>

#include "CRuntime/Msvcr110.h"
#include "K3D/Occluder/OccluderFile.h"
#include "K3D/PolygonClip.h"

namespace LyN::K3D {

namespace {

// The cascade's square is 1.1 x the longer diagonal of its slice, half of it each way from the centre
constexpr f32 kCascadeMargin = 1.1f;
constexpr f32 kHalf = 0.5f;

// The hull's eight points: the cascade's near quad, then the last cascade's far quad
constexpr int kQuadCorners = 4;
constexpr int kSliceCorners = 8;

// The box's four sides, which the hull polygon is clipped by
constexpr size_t kBoxSides = 4;

// The record's byte 1: the polygon's own plane is the one the portals' narrowing skips
constexpr u8 kHullSkippedPlanes = 1;

// 0x49DA40's lerps clamp the fraction to 0..1
f32 clamp01(f32 t) { return t < 0.0f ? 0.0f : (1.0f - t < 0.0f ? 1.0f : t); }

// The centre of a cascade's square in texels: truncated, then one less below zero (an exact negative integer goes one
// further, as there)
f32 texelFloor(f32 v) {
    f32 t = f32(i32(v));
    if (v < 0.0f) t -= 1.0f;
    return t;
}

}  // namespace

SunSlices::SunSlices(const SunView& view, f32 maxShadowDistance) {
    const Gear::Vec3& row0 = view.right;
    const Gear::Vec3& row1 = view.second;
    const Gear::Vec3& row2 = view.forward;
    const Gear::Vec3& position = view.position;

    // The frustum at f_MaxShadowDist: the half height tan(fov / 2) x the distance, the half width aspect x that
    const f32 halfHeight = LyN::CRuntime::libm_sse2_tanf(view.fieldOfView * 0.5f) * maxShadowDistance;
    const f32 halfWidth = view.aspect * halfHeight;
    const f32 negativeWidth = -halfWidth;
    const f32 negativeHeight = -halfHeight;
    const f32 centreX = position.x + row2.x * maxShadowDistance;
    const f32 centreY = position.y + row2.y * maxShadowDistance;
    const f32 centreZ = position.z + row2.z * maxShadowDistance;

    // The corners, each a sum in the exe's order (the assembly's, not the decompiler's: the first corner adds the second
    // product to the sum of the first and the centre, the others add the second product last)
    Gear::Vec3 farCorners[kQuadCorners];
    farCorners[0] = {negativeHeight * row1.x + (negativeWidth * row0.x + centreX),
                     negativeHeight * row1.y + (negativeWidth * row0.y + centreY),
                     negativeHeight * row1.z + (negativeWidth * row0.z + centreZ)};
    farCorners[1] = {negativeWidth * row0.x + centreX + row1.x * halfHeight,
                     negativeWidth * row0.y + centreY + row1.y * halfHeight,
                     negativeWidth * row0.z + centreZ + row1.z * halfHeight};
    farCorners[2] = {row0.x * halfWidth + centreX + negativeHeight * row1.x,
                     row0.y * halfWidth + centreY + negativeHeight * row1.y,
                     row0.z * halfWidth + centreZ + negativeHeight * row1.z};
    farCorners[3] = {row0.x * halfWidth + centreX + row1.x * halfHeight,
                     row0.y * halfWidth + centreY + row1.y * halfHeight,
                     row0.z * halfWidth + centreZ + row1.z * halfHeight};

    // The near plane's corners: the way from the camera to each, by the near plane over f_MaxShadowDist
    const f32 nearFraction = clamp01(view.nearPlane / maxShadowDistance);
    for (int i = 0; i < kQuadCorners; i++) {
        const Gear::Vec3& far = farCorners[i];
        nearCorners_[i] = {(far.x - position.x) * nearFraction + position.x,
                           (far.y - position.y) * nearFraction + position.y,
                           (far.z - position.z) * nearFraction + position.z};
        farMinusNear_[i] = far - nearCorners_[i];
    }
}

Gear::Vec3 SunSlices::corner(int index, f32 split) const {
    const f32 t = clamp01(split);
    const Gear::Vec3& delta = farMinusNear_[index];
    const Gear::Vec3& origin = nearCorners_[index];

    return {delta.x * t + origin.x, delta.y * t + origin.y, delta.z * t + origin.z};
}

SunLightSpace SunLightSpace::make(Gear::Vec3 axisX, Gear::Vec3 axisZ, Gear::Vec3 axisY, Gear::Vec3 position,
                                  Gear::Vec3 volumeMin, Gear::Vec3 volumeMax) {
    SunLightSpace light;
    light.axes[0] = axisX;
    light.axes[1] = axisZ;
    light.axes[2] = axisY;
    light.position = position;

    // The view: x along X, y along Z, depth along Y, each row's translation the position's projection reversed
    for (int r = 0; r < 3; r++) {
        light.view.at(r, 0) = light.axes[r].x;
        light.view.at(r, 1) = light.axes[r].y;
        light.view.at(r, 2) = light.axes[r].z;
        light.view.at(r, 3) = -Gear::dot(light.axes[r], position);
    }

    // The depth range (the exe's x, y and z halves of the volume): the volume's centre z around its half-diagonal
    const Gear::Vec3 centre = (volumeMin + volumeMax) * kHalf;
    const f32 reach = Gear::length(volumeMax - centre);
    light.zNear = centre.z - reach;
    light.zFar = centre.z + reach;

    return light;
}

void sunCascadeSplits(u32 cascadeCount, f32 cascadeFactor, const f32* cascadeSplit, f32* splits) {
    splits[cascadeCount] = 1.0f;
    for (i32 i = i32(cascadeCount) - 1, k = 0; i > 0; i--, k++) {
        splits[i] = cascadeFactor * cascadeSplit[k] * splits[i + 1];
    }

    splits[0] = 0.0f;
}

SunCascadePlacement placeSunCascade(const SunSlices& slices, const f32* splits, u32 cascadeCount, u32 index,
                                    const SunLightSpace& light, f32 texelSize) {
    SunCascadePlacement placement;

    // The slice's eight corners in the light's view: its near quad, then its far one
    Gear::Vec3 corners[kSliceCorners];
    for (int k = 0; k < kSliceCorners; k++) {
        corners[k] = light.view.transformPoint(slices.corner(k & 3, splits[index + u32(k >> 2)]));
    }

    f32 minX = corners[0].x;
    f32 maxX = corners[0].x;
    f32 minY = corners[0].y;
    f32 maxY = corners[0].y;

    for (int k = 1; k < kSliceCorners; k++) {
        if (corners[k].x - minX < 0.0f) minX = corners[k].x;
        if (maxX - corners[k].x < 0.0f) maxX = corners[k].x;
        if (corners[k].y - minY < 0.0f) minY = corners[k].y;
        if (maxY - corners[k].y < 0.0f) maxY = corners[k].y;
    }

    // The square: 1.1 x the longer of |P4 - P3| and |P4 - P7|, its centre snapped down to its texels
    const f32 firstDiagonal = Gear::length(corners[4] - corners[3]);
    const f32 secondDiagonal = Gear::length(corners[4] - corners[7]);
    const f32 diagonal = secondDiagonal - firstDiagonal < 0.0f ? firstDiagonal : secondDiagonal;
    const f32 texel = texelSize * diagonal * kCascadeMargin;
    const f32 half = diagonal * kCascadeMargin * kHalf;
    const f32 centreX = texelFloor((maxX + minX) * kHalf * (1.0f / texel));
    const f32 centreY = texelFloor((maxY + minY) * kHalf * (1.0f / texel));

    placement.left = texel * centreX - half;
    placement.right = texel * centreX + half;
    placement.top = texel * centreY + half;
    placement.bottom = texel * centreY - half;

    // The hull (the tail of 0x49DA40): the near quad's points and the last cascade's far quad's, each taken to the
    // light's view and put at the box's near depth, welded into a convex polygon (0xB72F10)...
    std::vector<Gear::Vec3> points(kSliceCorners);
    for (int k = 0; k < kQuadCorners; k++) {
        points[size_t(k)] = {corners[k].x, corners[k].y, light.zNear};
        const Gear::Vec3 farPoint = light.view.transformPoint(slices.corner(k, splits[cascadeCount]));
        points[size_t(kQuadCorners + k)] = {farPoint.x, farPoint.y, light.zNear};
    }

    const std::vector<Gear::Vec3> polygon = convexHull(points, kPolygonWeld);

    // ... clipped (0xB72650) by the box's four sides: x above left, x under right, y above bottom, y under top (the
    // x and y axes are DAT_00DB9338 (1, 0, 0) and DAT_00DB9344 (0, 1, 0); their negations carry the sign of a zero)
    const PolygonPlane sides[kBoxSides] = {{-1.0f, -0.0f, -0.0f, placement.left},
                                           {1.0f, 0.0f, 0.0f, -placement.right},
                                           {-0.0f, -1.0f, -0.0f, placement.bottom},
                                           {0.0f, 1.0f, 0.0f, -placement.top}};
    std::vector<Gear::Vec3> clipped = clipPolygonByPlanes(polygon, sides, kBoxSides);

    // The clipped polygon goes back to the world (the matrix of 0x506E10) and its points' mean is the centroid the
    // edge planes face
    Gear::Vec3 sum{0, 0, 0};
    for (Gear::Vec3& point : clipped) {
        const Gear::Vec3 inLight = point;
        point = {
            inLight.x * light.axes[0].x + inLight.y * light.axes[1].x + inLight.z * light.axes[2].x + light.position.x,
            inLight.x * light.axes[0].y + inLight.y * light.axes[1].y + inLight.z * light.axes[2].y + light.position.y,
            inLight.x * light.axes[0].z + inLight.y * light.axes[1].z + inLight.z * light.axes[2].z + light.position.z};
        sum = {sum.x + point.x, sum.y + point.y, sum.z + point.z};
    }

    // [I] A clipped polygon with no point (its plane would read the previous cascade's stale first point; the box
    // always holds the slice's near quad) leaves the record's one plane through the origin
    const f32 inverseCount = 1.0f / f32(clipped.size());
    const Gear::Vec3 centroid{sum.x * inverseCount, sum.y * inverseCount, sum.z * inverseCount};
    const Gear::Vec3 direction = light.axes[2];
    const Gear::Vec3 first = clipped.empty() ? Gear::Vec3{0, 0, 0} : clipped[0];

    // Plane 0: the polygon's own plane, its normal the light's direction reversed
    placement.hull.skip = kHullSkippedPlanes;
    placement.hull.planes.push_back({-direction.x, -direction.y, -direction.z,
                                     first.x * direction.x + first.y * direction.y + direction.z * first.z});

    // Planes 1..n: each edge's, along the light (0xB72780), faced to hold the centroid
    for (size_t i = 0; i < clipped.size(); i++) {
        const PlaneEq edge = planeAlongDirection(clipped[i], clipped[(i + 1) % clipped.size()], direction);
        PolygonPlane plane = {edge.n[0], edge.n[1], edge.n[2], edge.d};

        if (0.0f < centroid.y * plane[1] + plane[0] * centroid.x + centroid.z * plane[2] + plane[3]) {
            for (f32& coefficient : plane) coefficient = -coefficient;
        }

        placement.hull.planes.push_back(plane);
    }

    return placement;
}

}  // namespace LyN::K3D
