#pragma once

#include <vector>

#include "core/math.h"
#include "k3d/occluder/occlusion_view.h"

// An occluder as the visibility manager keeps it (K3D, the 0xB4-byte entry made by 0x4A3910 ->
// 0x4A5640 for an .occ modifier with a quad or more, 0x4A2D70) and the per-view steps that turn it
// into planes (0x4A5B70, 0x4A4820, 0x4A5D60, 0x4A4C80, 0x4A3A40). The selection that uses them is
// k3d/occluder/occluder_select.h. docs/formats/world.md (Occluders).
//
// The matrices of the view are k3d::OcclusionView (occlusion_view.h).
namespace k3d {

struct Occluder {
    // +0x00 / +0x04: the polygon's points, the world hull (0x4A5640)
    std::vector<core::Vec3> points;
    u32 stamp = 0;             // +0x08: the manager's pass count when it was last gathered (0x4A1E60)
    f32 center[3] = {};        // +0x0C: the box about the points, 1000 deeper than the lowest point (0x4A5640)
    f32 half[3] = {};          // +0x18
    f32 plane[4][4] = {};      // +0x24, +0x34, +0x44, +0x54: through the extremes; the camera and the left one; the camera and the right one; the polygon
    u8 planeCount = 0;         // +0x64
    f32 key = 0;               // +0x68: the largest -z of the projected points (the nearest), the gather's order
    f32 area = 0;              // +0x6C: the polygon's visible screen area (0x4A3A40), the pruning's order
    f32 reach = 0;             // +0x74: 10 x the box's horizontal half diagonal
    f32 left[3] = {}, right[3] = {};  // +0x78, +0x84: the extreme points in the world (0x4A4C80)
    u16 leftIndex = 0, rightIndex = 0;  // +0x90, +0x92
    f32 leftProj[4] = {}, rightProj[4] = {};  // +0x94, +0xA4: the extremes projected (x, y, z, w) by toClip

    // 0x4A5640 (via 0x4A3910): the entry for a polygon in the world (already welded); builds the box
    static Occluder make(const std::vector<core::Vec3>& worldHull);

    // 0x4A5B70 against a volume (its planes from `skip`; a plane that the box lies wholly outside of refuses)
    bool touches(const OcclusionView& v, const f32* planes, u8 planeCount, u8 skip) const;
    // 0x4A4820: projects the points, keeps the extremes in x among those in front (z in 0..1)
    bool project(const OcclusionView& v);
    // 0x4A4C80: the planes from the extremes; always 4 (a plane of the cameras and the polygon's)
    bool buildPlanes(const OcclusionView& v);
    // 0x4A3A40: the screen area of the part of the polygon (its extremes dropped 100 units) inside the view
    bool computeArea(const OcclusionView& v);
    // 0x4A5D60 (this = the one that may change, `other` the one it is tried against; the merge):
    // narrows this one's extremes where the other covers them; true when it changed
    bool narrowBy(const Occluder& other);
};

// 0x4A5CD0: whether the projected point p (x, y, z, w) lies in the strip between the extremes a and b: its x within
// theirs (by 1e-5) and, interpolating along the strip at its x, its z at or beyond the strip's and its y at or below it
bool pointInStrip(const f32* p, const f32* a, const f32* b);

}  // namespace k3d
