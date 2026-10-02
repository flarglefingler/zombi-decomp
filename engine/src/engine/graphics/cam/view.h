#pragma once

#include "abi/handles.h"
#include "core/math.h"

// The engine's viewports (CAM_View*: the exe's 0x615560 gives one by index; the gamecode's camera
// manager updates viewports 0..3, 0x102E0A60 / 0x102E0C10). What the renderer's view is made of:
// the camera object's matrix and the vertical field of view.
namespace cam {

constexpr size_t kViewCount = 4;

struct View {
    // The camera object's world matrix when CAM_ViewMatrixSet last took it (columns X right, Y
    // the view direction, Z up; the eye). The exe turns it into the view matrix (0x4B5B40: rows
    // X, Y, -Z, T); the renderer does that here.
    core::Mat4 matrix;
    f32 focal = 0;  // the vertical field of view, rad (+0xB4)
};

// Viewport `index` (0..3), or null.
const View* view(size_t index);

// The natives (abi/ai_function_table.h).
void CAM_ViewFocalSet(i64 viewport, f32 focal);        // 0x64A190: clamped to 0.05..2.8
void CAM_ViewMatrixSet(i64 viewport, zd_OBJ* camera);  // 0x64A4C0

}  // namespace cam
