#pragma once

#include "Gear/Math/Math.h"
#include "K3D/Visibility.h"

// SunCascades: where a sun's shadow cascades lie (the geometry of 0x49DA40, which 0x49D670 runs for the sun's buffer
// before its casters are collected). The view's frustum is cut into slices between f_MaxShadowDist x the splits;
// each cascade is an orthographic box down the light's Y axis around its slice, and the casters it draws are the ones
// its hull volume lets through (the "hull planes", the buffer's +0x60 record that 0x4B4150 points the collecting
// view's +0x230 at and 0x47C670 copies instead of the camera frustum). Specified in docs/formats/lighting.md (The
// shadow buffer). Built with -ffp-contract=off (scalar SSE, in the exe's order of operations): the corners, the box
// and the hull are sums of a dozen products whose last bit decides which side of an edge a caster falls on.
namespace LyN::K3D {

// The view the cascades cover: the camera matrix's rows X, -Z and Y and its position (0x49DA40's param_2, the camera at
// DAT_00D93F54 +0x40), the camera object's vertical field of view (+0x84) and near plane (+0x118), and the viewport's
// width over height
struct SunView {
    Gear::Vec3 right, second, forward, position;
    f32 fieldOfView = 0;
    f32 nearPlane = 0;
    f32 aspect = 1;
};

// The view frustum's corners at the near plane and at f_MaxShadowDist, and the points between them a slice is made of
class SunSlices {
public:
    SunSlices(const SunView& view, f32 maxShadowDistance);

    // One of the four corners (in the order 0x49DA40 lays them out: the left pair, then the right pair) of the frustum
    // at `split`: 0 the near plane, 1 f_MaxShadowDist, the fraction clamped to 0..1
    Gear::Vec3 corner(int index, f32 split) const;

private:
    Gear::Vec3 nearCorners_[4];
    Gear::Vec3 farMinusNear_[4];
};

// The sun's light space: the rows X, Z, Y and the position of 0x506E10's matrix, the view they make (the world to the
// light's x, y and depth) and the depth range of the light volume
struct SunLightSpace {
    Gear::Vec3 axes[3];
    Gear::Vec3 position;
    Gear::Mat4 view;
    f32 zNear = 0;
    f32 zFar = 0;

    // From the light object's axes X, Z and Y (0x506E10: its +0x20, +0x40 and +0x30), its position and the light
    // volume's corners (pt_Sun +0x10, +0x1C): the view is the rigid inverse (0x49DA40's +0x00), the depth range the
    // volume's centre z less and plus the distance from its centre to its corner
    static SunLightSpace make(Gear::Vec3 axisX, Gear::Vec3 axisZ, Gear::Vec3 axisY, Gear::Vec3 position,
                              Gear::Vec3 volumeMin, Gear::Vec3 volumeMax);
};

// The splits of the view's depth (0x49DA40: the buffer's four-lane array): 0 at the near plane, 1 at f_MaxShadowDist,
// each between the product of f_CascadeFactor, its f_CascadeVP and the next (`cascadeSplit` the four f_CascadeVP)
void sunCascadeSplits(u32 cascadeCount, f32 cascadeFactor, const f32* cascadeSplit, f32* splits);

// One cascade as 0x49DA40 places it: the square of its orthographic box (+0xF4, +0xF8, +0xFC, +0x100) and the hull
// volume of its collection (the +0x60 record: the polygon's own plane, then one plane per edge of the hull polygon
// along the light; `skip` is the record's byte 1, the one plane that does not narrow portals)
struct SunCascadePlacement {
    f32 left = 0;
    f32 right = 0;
    f32 bottom = 0;
    f32 top = 0;
    ViewVolume hull;
};

// Cascade `index` of `cascadeCount`, between splits[index] and splits[index + 1] (splits[cascadeCount] is 1): the box is
// 1.1 x the longer of its slice's diagonals, its centre snapped down to its texels (`texelSize`, 1 / the viewport's
// width); the hull is the convex polygon of the slice's near quad and the last cascade's far quad taken to the box's
// near depth, clipped by the box's four sides
SunCascadePlacement placeSunCascade(const SunSlices& slices, const f32* splits, u32 cascadeCount, u32 index,
                                    const SunLightSpace& light, f32 texelSize);

}  // namespace LyN::K3D
