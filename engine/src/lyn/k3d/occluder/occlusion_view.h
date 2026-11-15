#pragma once

#include "gear/types.h"

// What the occluder code reads of a view: the visibility manager's matrices (made at the start of
// a view by 0x4A5860 from the render device's camera, DAT_00D93CB0), the device's, and the view's
// frustum record (DAT_00D93CC0, 0x47C890). The exe's matrices are rows of vec4 (a point is a row
// vector, M[row * 4 + column]); the arrays here keep that layout and the exe's offsets in their
// comments, so the golden against the exe (tools/occluder_golden.py) compares like with like.
namespace k3d {

// The device's camera as 0x4A5860 reads it
struct DeviceCamera {
    f32 projection[16] = {};     // device +0xA0: the active projection (D3D: P00 = P11 / aspect, P11 = 1 / tan(fovY / 2),
                                 // P22 = zf / (zf - zn), P23 = 1, P32 = -zn zf / (zf - zn))
    f32 cameraToWorld[16] = {};  // device +0x120: the inverse of the view: rows right, up, forward, position
    f32 viewProj[16] = {};       // device +0x1A0: the view's clip matrix (x, y in -1..1, z in 0..1 for the x/w, y/w, z/w)
};

struct OcclusionView {
    f32 toClip[16] = {};      // manager +0x2F4: world to (x, y, z, w), z in 0..1 over depths 1 to about 101 (0x4A5860)
    f32 fromClip[16] = {};    // manager +0x334: (x w, y w, z w, w) back to the world (0x4A5860)
    f32 viewProj[16] = {};    // device +0x1A0: for the screen area (0x4A3A40)
    f32 nearPlane[4] = {};    // frustum +0x40 (DAT_00D93D00): the camera's near plane, outward normal
    f32 farDistance = 3000;   // DAT_00D93CA4: 1.05 x the depth from the near to the far plane
    bool orthographic = false;  // frustum +0xA0 (DAT_00D93D60): the device projection's [2][3] is 0
    f32 direction[3] = {};    // frustum +0xCC (DAT_00D93D8C): the view's forward axis
    f32 eye[3] = {};          // frustum +0xDC (DAT_00D93D9C): the camera position
    bool merge = true;        // device +0x3CC: the occluders may merge (set at 0x475F94)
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
OcclusionView occlusionViewForCamera(const f32 eye[3], const f32 right[3], const f32 up[3], const f32 forward[3], f32 fovY,
                                     f32 aspect, f32 zNear, f32 zFar, const f32 nearPlane[4], f32 farDistance);

// The base library's matrix routines the manager uses (0x478AA0 product, 0x478360 rigid inverse, 0x478470 general inverse),
// kept to the exe's order of operations
void matrixProduct(f32 dst[16], const f32 a[16], const f32 b[16]);
void matrixRigidInverse(f32 dst[16], const f32 src[16]);
void matrixInverse(f32 dst[16], const f32 src[16]);

}  // namespace k3d
