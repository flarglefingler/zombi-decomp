#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// Occluder (header): the occluder entry of the visibility manager, the matrices of a view it reads, and the steps that
// turn an occluder into planes for a view.
//   DeviceCamera       the render device's camera as 0x4A5860 reads it (projection, camera-to-world, view-projection)
//   OcclusionView      what the occluder code reads of a view: the manager's matrices, the near plane, the eye
//   Occluder           the 0xB4-byte entry made by 0x4A5640: its box, and `touches`, `project`, `buildPlanes`,
//                      `computeArea`, `narrowBy` (the per-view steps)
//   makeOcclusionView / occlusionViewForCamera and the matrix routines they use (0x478AA0, 0x478360, 0x478470)
// Was: occluder.h / occluder.cpp, occlusion_view.h / occlusion_view.cpp. Specified in docs/formats/world.md
// (Occluders); checked against the exe by tools/occluder_golden.py (zd_dump --check-occluders).

namespace LyN::K3D {

// What the occluder code reads of a view: the visibility manager's matrices (made at the start of
// a view by 0x4A5860 from the render device's camera, DAT_00D93CB0), the device's, and the view's
// frustum record (DAT_00D93CC0, 0x47C890). The exe's matrices are rows of vec4 (a point is a row
// vector, M[row * 4 + column]); the arrays here keep that layout and the exe's offsets in their
// comments, so the golden against the exe (tools/occluder_golden.py) compares like with like.
// The device's camera as 0x4A5860 reads it
struct DeviceCamera {
    f32 projection[16] = {};  // device +0xA0: the active projection (D3D: P00 = P11 / aspect, P11 = 1 / tan(fovY / 2),

    // P22 = zf / (zf - zn), P23 = 1, P32 = -zn zf / (zf - zn))
    f32 cameraToWorld[16] = {};  // device +0x120: the inverse of the view: rows right, up, forward, position

    // device +0x1A0: the view's clip matrix (x, y in -1..1, z in 0..1 for the x/w, y/w, z/w)
    f32 viewProj[16] = {};
};

struct OcclusionView {
    f32 toClip[16] = {};  // manager +0x2F4: world to (x, y, z, w), z in 0..1 over depths 1 to about 101 (0x4A5860)
    f32 fromClip[16] = {};  // manager +0x334: (x w, y w, z w, w) back to the world (0x4A5860)
    f32 viewProj[16] = {};  // device +0x1A0: for the screen area (0x4A3A40)
    f32 nearPlane[4] = {};  // frustum +0x40 (DAT_00D93D00): the camera's near plane, outward normal
    f32 farDistance = 3000;  // DAT_00D93CA4: 1.05 x the depth from the near to the far plane
    bool orthographic = false;  // frustum +0xA0 (DAT_00D93D60): the device projection's [2][3] is 0
    f32 direction[3] = {};  // frustum +0xCC (DAT_00D93D8C): the view's forward axis
    f32 eye[3] = {};  // frustum +0xDC (DAT_00D93D9C): the camera position
    bool merge = true;  // device +0x3CC: the occluders may merge (set at 0x475F94)
};

// 0x4A5860: the manager's matrices for a camera. A camera turned about the vertical only (the roll and the
// pitch taken out: its right and forward axes flattened to the XY plane, its up (0, 0, 1)) seen through the
// device's projection with its x scale narrowed (by 0.8 and by the up axis' lean, not below 0.1) and a fixed
// depth range of 1 to 101 (P22 = 1.0100, P32 = -1.0100): toClip = view * P', fromClip = inverse(P') * cameraToWorld.
// The rest of the view is the caller's: nearPlane, farDistance, direction (the forward axis) and eye.
OcclusionView makeOcclusionView(const DeviceCamera& device, const f32 nearPlane[4], f32 farDistance);

// The view of a camera for the occluders: the device state (cameraToWorld from the camera's axes and position, the D3D
// projection of its lens and clip planes, viewProj = the camera's view times it) passed to makeOcclusionView.
// `nearPlane` and `farDistance` are the view's frustum record's (SectorCamera).
OcclusionView occlusionViewForCamera(const f32 eye[3], const f32 right[3], const f32 up[3], const f32 forward[3],
                                     f32 fovY, f32 aspect, f32 zNear, f32 zFar, const f32 nearPlane[4],
                                     f32 farDistance);

// The base library's matrix routines the manager uses (0x478AA0 product, 0x478360 rigid inverse, 0x478470 general inverse),
// kept to the exe's order of operations
void matrixProduct(f32 dst[16], const f32 a[16], const f32 b[16]);
void matrixRigidInverse(f32 dst[16], const f32 src[16]);
void matrixInverse(f32 dst[16], const f32 src[16]);

// An occluder as the visibility manager keeps it (K3D, the 0xB4-byte entry made by 0x4A3910 ->
// 0x4A5640 for an .occ modifier with a quad or more, 0x4A2D70) and the per-view steps that turn it
// into planes (0x4A5B70, 0x4A4820, 0x4A5D60, 0x4A4C80, 0x4A3A40). The selection that uses them is
// K3D/Occluder/OccluderSelect.h. docs/formats/world.md (Occluders).
//
// The matrices of the view are k3d::OcclusionView (Occluder.h).
struct Occluder {
    // +0x00 / +0x04: the polygon's points, the world hull (0x4A5640)
    std::vector<Gear::Vec3> points;
    u32 stamp = 0;  // +0x08: the manager's pass count when it was last gathered (0x4A1E60)
    f32 center[3] = {};  // +0x0C: the box about the points, 1000 deeper than the lowest point (0x4A5640)
    f32 half[3] = {};  // +0x18

    // +0x24, +0x34, +0x44, +0x54: through the extremes; the camera and the left one; the camera and the right one; the polygon
    f32 plane[4][4] = {};
    u8 planeCount = 0;  // +0x64
    f32 key = 0;  // +0x68: the largest -z of the projected points (the nearest), the gather's order
    f32 area = 0;  // +0x6C: the polygon's visible screen area (0x4A3A40), the pruning's order
    f32 reach = 0;  // +0x74: 10 x the box's horizontal half diagonal

    // +0x78, +0x84: the extreme points in the world (0x4A4C80)
    f32 left[3] = {};
    f32 right[3] = {};

    // +0x90, +0x92
    u16 leftIndex = 0;
    u16 rightIndex = 0;

    // +0x94, +0xA4: the extremes projected (x, y, z, w) by toClip
    f32 leftProj[4] = {};
    f32 rightProj[4] = {};

    // 0x4A5640 (via 0x4A3910): the entry for a polygon in the world (already welded); builds the box
    static Occluder make(const std::vector<Gear::Vec3>& worldHull);

    // 0x4A5B70 against a volume (its planes from `skip`; a plane that the box lies wholly outside of refuses)
    bool touches(const OcclusionView& view, const f32* planes, u8 volumePlaneCount, u8 skip) const;

    // 0x4A4820: projects the points, keeps the extremes in x among those in front (z in 0..1)
    bool project(const OcclusionView& view);

    // 0x4A4C80: the planes from the extremes; always 4 (a plane of the cameras and the polygon's)
    bool buildPlanes(const OcclusionView& view);

    // 0x4A3A40: the screen area of the part of the polygon (its extremes dropped 100 units) inside the view
    bool computeArea(const OcclusionView& view);

    // 0x4A5D60 (this = the one that may change, `other` the one it is tried against; the merge):
    // narrows this one's extremes where the other covers them; true when it changed
    bool narrowBy(const Occluder& other);
};

// 0x4A5CD0: whether the projected point p (x, y, z, w) lies in the strip between the extremes a and b: its x within
// theirs (by 1e-5) and, interpolating along the strip at its x, its z at or beyond the strip's and its y at or below it
bool pointInStrip(const f32* p, const f32* a, const f32* b);

}  // namespace LyN::K3D
