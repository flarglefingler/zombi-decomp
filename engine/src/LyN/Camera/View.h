#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// The engine's viewports (CAM_View*: the exe's 0x615560 gives one by index; the gamecode's camera
// manager updates viewports 0..3, 0x102E0A60 / 0x102E0C10). What the renderer's view is made of:
// the camera object's matrix and the vertical field of view.
namespace LyN::Camera {

constexpr size_t kViewCount = 4;

struct View {
    // The camera object's world matrix when CAM_ViewMatrixSet last took it (columns X right, Y
    // the view direction, Z up; the eye). The exe turns it into the view matrix (0x4B5B40: rows
    // X, Y, -Z, T); the renderer does that here.
    Gear::Mat4 matrix;
    f32 focal = 0;  // the vertical field of view, rad (+0xB4)
    f32 cameraRatio = 1;   // source CAM +0xB4 -> view block +0x88 (0x4B5A30)
    u32 cameraFlags = 0;   // source CAM +0xAC bit 0 -> view block +0x80

    // The rectangle on its display, CAM_ViewRectSet's x, y, width, height (+0x154..+0x160)
    f32 rect[4] = {0, 0, 1, 1};
    u32 flags = 0;          // +0x164: CAM_ViewFlagsSet's

    // lynutils::DisplayInterface's (Camera/display_interface.h): the displays it renders to (+0x16C:
    // 0x100 the TV, 0x200 the GamePad, 1 << its index), +0x170, and on (+0x174)
    u32 displayFlags = 0;
    u32 displayFlags2 = 0;
    bool displayOn = false;

    // [I] Whether CAM_ViewMatrixSet has given it a camera's matrix: the exe's view keeps its camera
    // object; which views render where is the renderer's (docs/deviations.md T82)
    bool hasCamera = false;
};

// Viewport `index` (0..3), or null.
const View* view(size_t index);
View* viewMutable(size_t index);

// The natives (Abi/AiFunctionTable.h).
void CAM_ViewFocalSet(i64 viewport, f32 focal);        // 0x64A190: clamped to 0.05..2.8
void CAM_ViewMatrixSet(i64 viewport, OBJ* camera);  // 0x64A4C0

// 0x64A5A0: the view's position (+0x60..+0x68), the translation of the matrix CAM_ViewMatrixSet took
void CAM_ViewPosGet(i64 viewport, Gear::Vec3* out);
void CAM_ViewBankingGet(i64 viewport, Gear::Vec3* out);  // 0x649ED0, source object's Z
void CAM_ViewHorizonGet(i64 viewport, Gear::Vec3* out);  // 0x64A280, source object's X
void CAM_ViewSightGet(i64 viewport, Gear::Vec3* out);    // 0x64AA40, source object's Y
void CAM_ViewFlagsSet(i64 viewport, i64 set, i64 clear);  // 0x64A020 -> 0x6155A0: +0x164 = (flags & ~clear) | set
void CAM_ViewRectSet(i64 viewport, f32 x, f32 y, f32 w, f32 h);  // 0x64A8C0: +0x154..+0x160

// 0x649DF0 -> 0x48C7A0(out, position, 1, 0, 0): the point in the viewport's view space (0x4B5B40:
// x along the camera's X, y along its −Z, the depth along its Y, the sight); in front (depth > 0)
// x and y from 0 to 1 across the viewport (the centre plus the projection's scale × x / depth,
// over the size), behind 2^31 both; z the depth; a viewport without a camera gives zeros. [I] The
// scale and the size are the viewport's (+0x144, +0x10..+0x24): here the vertical field of view's
// over a 16:9 viewport (docs/deviations.md T69)
void CAM_View3Dto2D(i64 viewport, const Gear::Vec3* position, Gear::Vec3* out);

// 0x649D10 -> 0x48C510(out, in, 1, 0, 0, 0): CAM_View3Dto2D's inverse: the screen point (x and y from 0
// to 1 across the viewport, z the depth as CAM_View3Dto2D gives it) back to the world: the viewport's
// pixels from the centre, times the depth over the projection's scale, through the view's frame (X, -Z, Y,
// the eye). `out` may be `in`. [I] The same scale, size and always-perspective as CAM_View3Dto2D
void CAM_View2Dto3D(i64 viewport, const Gear::Vec3* in, Gear::Vec3* out);

// 0x48AEA0 (the viewport's, from OBJ_BVView3Dto2DRect): the box `lo`..`hi` (object space) through
// the matrix `m`, its corners (the centre ± the half size; one missed, known-bugs #112) each projected as CAM_View3Dto2D
// projects a point; `min` and `max` the 2D box around them (x, y; z the depth; a corner behind the
// camera at 2^31), from ±0x7F7FFFF8; true when a corner is on screen (x and y within 0..1, in front)
bool View3Dto2DRect(i64 viewport, Gear::Vec3 lo, Gear::Vec3 hi, const Gear::Mat4& m, Gear::Vec3* min, Gear::Vec3* max);

}  // namespace LyN::Camera
