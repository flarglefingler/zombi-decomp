#include "cam/view.h"

#include <algorithm>
#include <bit>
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

void CAM_ViewPosGet(i64 viewport, core::Vec3* out) {
    // 0x64A5A0 (0x615560 for the view, no check)
    if (!out) return;
    const View* v = at(viewport);
    *out = v ? core::Vec3{v->matrix.at(0, 3), v->matrix.at(1, 3), v->matrix.at(2, 3)} : core::Vec3{};
}

void CAM_ViewBankingGet(i64 viewport, core::Vec3* out) {
    // 0x649ED0: the EXE takes the negative of its view's +0x40 column.
    // 0x4B5B40 made that column by negating the source object's Z axis.
    if (!out) return;
    const View* v = at(viewport);
    *out = v ? core::Vec3{v->matrix.at(0, 2), v->matrix.at(1, 2), v->matrix.at(2, 2)} : core::Vec3{};
}

void CAM_ViewHorizonGet(i64 viewport, core::Vec3* out) {
    // 0x64A280 and 0x4B5B40: viewport +0x30 is the source object's X.
    if (!out) return;
    const View* v = at(viewport);
    *out = v ? core::Vec3{v->matrix.at(0, 0), v->matrix.at(1, 0), v->matrix.at(2, 0)} : core::Vec3{};
}

void CAM_ViewSightGet(i64 viewport, core::Vec3* out) {
    // 0x64AA40 and 0x4B5B40: viewport +0x50 is the source object's Y.
    if (!out) return;
    const View* v = at(viewport);
    *out = v ? core::Vec3{v->matrix.at(0, 1), v->matrix.at(1, 1), v->matrix.at(2, 1)} : core::Vec3{};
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
    // 0x48C7A0: divide by depth, then the view's pixel width and height.
    // [I] The host fits view 1 to the 854 × 480 HUD_MENU_COMMANDER stage (T282).
    // Other views still use their logical 1280 × 720 display here (T69).
    const f32 width = viewport == 1 ? 854.0f : 1280.0f;
    const f32 height = viewport == 1 ? 480.0f : 720.0f;
    const f32 scale = (height * 0.5f) / std::tan(v->focal * 0.5f);
    *out = {(width * 0.5f + scale * (x * (1.0f / depth))) / width,
            (height * 0.5f + scale * (y * (1.0f / depth))) / height, depth};
}

bool View3Dto2DRect(i64 viewport, core::Vec3 lo, core::Vec3 hi, const core::Mat4& m, core::Vec3* min, core::Vec3* max) {
    // 0x48AEA0
    const core::Vec3 half{(hi.x - lo.x) * 0.5f, (hi.y - lo.y) * 0.5f, (hi.z - lo.z) * 0.5f};
    const core::Vec3 c{lo.x + half.x, lo.y + half.y, lo.z + half.z};
    const f32 x0 = c.x - half.x, x1 = c.x + half.x, y0 = c.y - half.y, y1 = c.y + half.y;
    const f32 z0 = c.z - half.z, z1 = c.z + half.z;
    // The original's eight: its sixth takes x0 where x1 was meant, so (x0, y0, z1) comes twice and
    // (x1, y1, z0) never (known-bugs #112)
    const core::Vec3 corners[8] = {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0},
                                   {x1, y0, z0}, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}};
    const f32 big = std::bit_cast<f32>(0x7F7FFFF8u);
    *min = {big, big, big};
    *max = {-big, -big, -big};
    i32 shown = 0;
    for (const core::Vec3& k : corners) {
        // The corner through the matrix (0xB65140's 4x4 of the transform block)
        const core::Vec3 w{(m.at(0, 0) * k.x + m.at(0, 1) * k.y) + m.at(0, 2) * k.z + m.at(0, 3),
                           (m.at(1, 0) * k.x + m.at(1, 1) * k.y) + m.at(1, 2) * k.z + m.at(1, 3),
                           (m.at(2, 0) * k.x + m.at(2, 1) * k.y) + m.at(2, 2) * k.z + m.at(2, 3)};
        core::Vec3 p;
        CAM_View3Dto2D(viewport, &w, &p);
        if (0.0f <= p.x && p.x <= 1.0f && 0.0f <= p.y && p.y <= 1.0f && 0.0f < p.z) shown++;
        if (p.x - min->x < 0.0f) min->x = p.x;
        if (p.y - min->y < 0.0f) min->y = p.y;
        if (p.z - min->z < 0.0f) min->z = p.z;
        if (!(0.0f <= max->x - p.x)) max->x = p.x;
        if (max->y - p.y < 0.0f) max->y = p.y;
        if (max->z - p.z < 0.0f) max->z = p.z;
    }
    return shown != 0;
}

}  // namespace cam
