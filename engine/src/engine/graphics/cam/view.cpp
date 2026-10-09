#include "cam/view.h"

#include <algorithm>
#include <cmath>

namespace cam {

namespace {
View g_views[kViewCount];

View* at(i64 index) { return index >= 0 && size_t(index) < kViewCount ? &g_views[index] : nullptr; }
}  // namespace

const View* view(size_t index) { return index < kViewCount ? &g_views[index] : nullptr; }
View* viewMutable(size_t index) { return index < kViewCount ? &g_views[index] : nullptr; }

void CAM_ViewFocalSet(i64 viewport, f32 focal) {
    // 0x64A190: below 0.05 gives 0.05, above 2.8 gives 2.8
    if (View* v = at(viewport)) v->focal = std::clamp(focal, 0.05f, 2.8f);
}

void CAM_ViewMatrixSet(i64 viewport, zd_OBJ* camera) {
    if (View* v = at(viewport); v && camera) {
        camera->zd_MatrixGetM44(&v->matrix);
        v->hasCamera = true;
    }
}

void CAM_ViewFlagsSet(i64 viewport, i64 set, i64 clear) {
    // 0x64A020 -> 0x6155A0
    if (View* v = at(viewport)) v->flags = (v->flags & ~u32(clear)) | u32(set);
}

void CAM_ViewRectSet(i64 viewport, f32 x, f32 y, f32 w, f32 h) {
    // 0x64A8C0
    if (View* v = at(viewport)) {
        v->rect[0] = x;
        v->rect[1] = y;
        v->rect[2] = w;
        v->rect[3] = h;
    }
}

void CAM_View3Dto2D(i64 viewport, const core::Vec3* position, core::Vec3* out) {
    View* v = at(viewport);
    if (!out) return;
    if (!v || !position || v->focal <= 0.0f) {
        *out = {0, 0, 0};
        return;
    }
    // The camera's columns: X right, Y the sight, Z up; its translation the eye
    const core::Mat4& m = v->matrix;
    const core::Vec3 d{position->x - m.at(0, 3), position->y - m.at(1, 3), position->z - m.at(2, 3)};
    const f32 x = d.x * m.at(0, 0) + d.y * m.at(1, 0) + d.z * m.at(2, 0);
    const f32 depth = d.x * m.at(0, 1) + d.y * m.at(1, 1) + d.z * m.at(2, 1);
    const f32 y = -(d.x * m.at(0, 2) + d.y * m.at(1, 2) + d.z * m.at(2, 2));
    if (!(0.0f < depth)) {
        *out = {2147483648.0f, 2147483648.0f, depth};
        return;
    }
    constexpr f32 kWidth = 1280.0f, kHeight = 720.0f;  // [I]
    const f32 scale = (kHeight * 0.5f) / std::tan(v->focal * 0.5f);
    *out = {(kWidth * 0.5f + scale * (x * (1.0f / depth))) / kWidth,
            (kHeight * 0.5f + scale * (y * (1.0f / depth))) / kHeight, depth};
}

}  // namespace cam
