#include "Camera/View.h"

#include <algorithm>
#include <bit>
#include <cmath>

// View (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   View.cpp                           (no class of its own)
//   display_viewport.cpp               (no class of its own)
//   display_interface.cpp              (no class of its own)

namespace LyN::Camera {

namespace {
View g_views[kViewCount];

View* at(i64 index) { return index >= 0 && size_t(index) < kViewCount ? &g_views[index] : nullptr; }

// The viewport's size in pixels and the projection's scale (+0x144) that CAM_View3Dto2D and CAM_View2Dto3D share.
// [I] The host fits view 1 to the 854 × 480 HUD_MENU_COMMANDER stage (T282).
// Other views still use their logical 1280 × 720 display here (T69).
struct ScreenSize {
    f32 width;
    f32 height;
    f32 scale;
};

ScreenSize screenSize(i64 viewport, const View& v) {
    ScreenSize s;
    s.width = viewport == 1 ? 854.0f : 1280.0f;
    s.height = viewport == 1 ? 480.0f : 720.0f;
    s.scale = (s.height * 0.5f) / std::tan(v.focal * 0.5f);

    return s;
}
}  // namespace

const View* view(size_t index) { return index < kViewCount ? &g_views[index] : nullptr; }
View* viewMutable(size_t index) { return index < kViewCount ? &g_views[index] : nullptr; }

void CAM_ViewFocalSet(i64 viewport, f32 focal) {
    // 0x64A190: below 0.05 gives 0.05, above 2.8 gives 2.8
    if (View* v = at(viewport)) v->focal = std::clamp(focal, 0.05f, 2.8f);
}

void CAM_ViewMatrixSet(i64 viewport, OBJ* camera) {
    if (View* v = at(viewport); v && camera) {
        camera->matrixGetM44(&v->matrix);
        v->hasCamera = true;
    }
}

void CAM_ViewPosGet(i64 viewport, Gear::Vec3* out) {
    // 0x64A5A0 (0x615560 for the view, no check)
    if (!out) return;
    const View* v = at(viewport);
    *out = v ? Gear::Vec3{v->matrix.at(0, 3), v->matrix.at(1, 3), v->matrix.at(2, 3)} : Gear::Vec3{};
}

void CAM_ViewBankingGet(i64 viewport, Gear::Vec3* out) {
    // 0x649ED0: the EXE takes the negative of its view's +0x40 column.
    // 0x4B5B40 made that column by negating the source object's Z axis.
    if (!out) return;
    const View* v = at(viewport);
    *out = v ? Gear::Vec3{v->matrix.at(0, 2), v->matrix.at(1, 2), v->matrix.at(2, 2)} : Gear::Vec3{};
}

void CAM_ViewHorizonGet(i64 viewport, Gear::Vec3* out) {
    // 0x64A280 and 0x4B5B40: viewport +0x30 is the source object's X.
    if (!out) return;
    const View* v = at(viewport);
    *out = v ? Gear::Vec3{v->matrix.at(0, 0), v->matrix.at(1, 0), v->matrix.at(2, 0)} : Gear::Vec3{};
}

void CAM_ViewSightGet(i64 viewport, Gear::Vec3* out) {
    // 0x64AA40 and 0x4B5B40: viewport +0x50 is the source object's Y.
    if (!out) return;
    const View* v = at(viewport);
    *out = v ? Gear::Vec3{v->matrix.at(0, 1), v->matrix.at(1, 1), v->matrix.at(2, 1)} : Gear::Vec3{};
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

void CAM_View3Dto2D(i64 viewport, const Gear::Vec3* position, Gear::Vec3* out) {
    // 0x649DF0 -> 0x48C7A0(out, in, 1, 0, 0): the point through the viewport's inverse block (+0x70..+0xAF, made by
    // 0x4B5B40 -> 0x478360 from the view block +0x30: the axes X, -Z, Y and the eye, transposed, the eye carried by
    // -(axis . eye)), then the projection. The exe's order of operations is kept
    View* v = at(viewport);
    if (!out) return;
    if (!v || !position || v->focal <= 0.0f) {
        *out = {0, 0, 0};
        return;
    }

    const Gear::Mat4& m = v->matrix;
    const f32 xx = m.at(0, 0), xy = m.at(1, 0), xz = m.at(2, 0);  // +0x30: X
    const f32 bx = -m.at(0, 2), by = -m.at(1, 2), bz = -m.at(2, 2);  // +0x40: -Z (the banking's negative)
    const f32 sx = m.at(0, 1), sy = m.at(1, 1), sz = m.at(2, 1);  // +0x50: Y (the sight)

    // 0x478360: the translation row of the inverse, from the negated eye (+0x60)
    const f32 n0 = -m.at(0, 3), n1 = -m.at(1, 3), n2 = -m.at(2, 3);
    const f32 t0 = (xx * n0 + n1 * xy) + xz * n2;
    const f32 t1 = (bx * n0 + n1 * by) + bz * n2;
    const f32 t2 = (sy * n1 + n0 * sx) + sz * n2;
    const f32 px = position->x, py = position->y, pz = position->z;
    const f32 x = ((xy * py + px * xx) + xz * pz) + t0;
    const f32 y = ((bx * px + by * py) + bz * pz) + t1;
    const f32 depth = ((sx * px + sy * py) + sz * pz) + t2;

    if (!(0.0f < depth)) {
        *out = {2147483648.0f, 2147483648.0f, depth};
        return;
    }

    // 0x48C7A0: scaled by the projection, divided by the depth (the scale first), the centre (+0x20, +0x24) added,
    // the viewport's own offset (+0x18, +0x1C: [I] 0) taken off, divided by the pixel width and height
    const ScreenSize screen = screenSize(viewport, *v);
    const f32 inverseDepth = 1.0f / depth;
    const f32 sxp = (screen.scale * x) * inverseDepth;
    const f32 syp = inverseDepth * (screen.scale * y);

    *out = {((screen.width * 0.5f + sxp) - 0.0f) / screen.width, ((screen.height * 0.5f + syp) - 0.0f) / screen.height,
            depth};
}

void CAM_View2Dto3D(i64 viewport, const Gear::Vec3* in, Gear::Vec3* out) {
    // 0x649D10 -> 0x48C510(out, in, 1, 0, 0, 0): the inverse of CAM_View3Dto2D. A viewport without a
    // camera is not tested in the exe (0x615560 gives the viewport whatever it holds).
    // [I] Zeros for one the engine has no camera or focal for, as CAM_View3Dto2D, and the
    // perspective branch only (the view's flag bit 0 set, +0xB0), which it too takes always
    View* v = at(viewport);
    if (!out) return;
    if (!v || !in || v->focal <= 0.0f) {
        *out = {0, 0, 0};
        return;
    }

    const Gear::Vec3 p = *in;  // 0x48C510 reads the point before it writes (out may be in)
    const ScreenSize screen = screenSize(viewport, *v);

    // 0x48C513..0x48C53E: the scale's inverse (0xD250C0 is 1.0), times the depth
    const f32 depthOverScale = p.z * (1.0f / screen.scale);

    // 0x48C541..0x48C5F1: the pixels (the width and height times x and y; the viewport's own offset +0x18 and
    // +0x1C is [I] 0 here as in CAM_View3Dto2D), the centre (+0x20, +0x24: half the size) off them, times it
    const f32 x = (screen.width * p.x - screen.width * 0.5f) * depthOverScale;
    const f32 y = (screen.height * p.y - screen.height * 0.5f) * depthOverScale;
    const f32 depth = p.z;

    // 0x48C61D..0x48C6A7: through the view's frame (+0x30..+0x6F: rows X, then -Z (CAM_ViewBankingGet takes
    // its negative), Y and the eye), the first row's product with y, then x's, the third's, the eye
    const Gear::Mat4& m = v->matrix;
    *out = {(((-m.at(0, 2)) * y + m.at(0, 0) * x) + m.at(0, 1) * depth) + m.at(0, 3),
            (((-m.at(1, 2)) * y + m.at(1, 0) * x) + m.at(1, 1) * depth) + m.at(1, 3),
            (((-m.at(2, 2)) * y + m.at(2, 0) * x) + m.at(2, 1) * depth) + m.at(2, 3)};
}

bool View3Dto2DRect(i64 viewport, Gear::Vec3 lo, Gear::Vec3 hi, const Gear::Mat4& m, Gear::Vec3* min, Gear::Vec3* max) {
    // 0x48AEA0
    const Gear::Vec3 half{(hi.x - lo.x) * 0.5f, (hi.y - lo.y) * 0.5f, (hi.z - lo.z) * 0.5f};
    const Gear::Vec3 c{lo.x + half.x, lo.y + half.y, lo.z + half.z};
    const f32 x0 = c.x - half.x, x1 = c.x + half.x, y0 = c.y - half.y, y1 = c.y + half.y;
    const f32 z0 = c.z - half.z, z1 = c.z + half.z;

    // The original's eight: its sixth takes x0 where x1 was meant, so (x0, y0, z1) comes twice and
    // (x1, y1, z0) never (known-bugs #112)
    const Gear::Vec3 corners[8] = {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0},
                                   {x1, y0, z0}, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}};
    const f32 big = std::bit_cast<f32>(0x7F7FFFF8u);

    *min = {big, big, big};
    *max = {-big, -big, -big};
    i32 shown = 0;
    for (const Gear::Vec3& k : corners) {
        // The corner through the matrix (0xB65140's 4x4 of the transform block)
        const Gear::Vec3 w{(m.at(0, 0) * k.x + m.at(0, 1) * k.y) + m.at(0, 2) * k.z + m.at(0, 3),
                           (m.at(1, 0) * k.x + m.at(1, 1) * k.y) + m.at(1, 2) * k.z + m.at(1, 3),
                           (m.at(2, 0) * k.x + m.at(2, 1) * k.y) + m.at(2, 2) * k.z + m.at(2, 3)};
        Gear::Vec3 p;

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

}  // namespace LyN::Camera

namespace LyN::K3D {

f32 ratioAspect(u32 ratio) {
    switch (ratio) {  // 0x48D240
        case 0:
            return 0.0f;
        case 1:
            return 1.3333333f;
        case 2:
            return 2.4f;
        case 3:
            return 1.7777778f;
        case 4:
            return 1.6f;
        case 5:
            return 1.25f;
        case 6:
            return 1.0f;
        case 7:
            return 1.5f;
        default:
            return -1.0f;
    }
}

Viewport displayViewport(u32 ratio, u32 windowWidth, u32 windowHeight) {
    // 0x48D2D0, in single precision with x87's round to nearest even (std::nearbyint)
    Viewport v{0, 0, windowWidth, windowHeight};
    if (ratio == 0) return v;
    const f32 aspect = ratioAspect(ratio);
    const i32 w = i32(windowWidth), h = i32(windowHeight);
    const f32 fitHeight = f32(w) / aspect;  // the height the window's width gives at that aspect

    if (fitHeight < f32(h)) {               // taller than the ratio: bars above and below
        v.y = u32(std::nearbyint((f32(h - i32(fitHeight)) + 1.0f) * 0.5f));
        v.height = u32(std::nearbyint(fitHeight + 0.5f));
    }

    const f32 fitWidth = f32(h) * aspect;
    if (fitWidth < f32(w)) {  // wider: bars at the sides
        v.height = windowHeight;
        v.x = u32(std::nearbyint((f32(w - i32(fitWidth)) + 1.0f) * 0.5f));
        v.width = u32(std::nearbyint(fitWidth + 0.5f));
    }

    return v;
}

}  // namespace LyN::K3D

namespace LyN::Camera {

void DisplayInterface::viewDisplaySet(u32 view, u32 value, u32 mask) {
    // 0x6D8FE0: a view below 4 (0x615560)
    if (View* v = view < kViewCount ? viewMutable(view) : nullptr) v->displayFlags = (v->displayFlags & ~mask) | value;
}

void DisplayInterface::viewDisplay2Set(u32 view, u32 value, u32 mask) {
    // 0x6D9030
    if (View* v = view < kViewCount ? viewMutable(view) : nullptr)
        v->displayFlags2 = (v->displayFlags2 & ~mask) | value;
}

void DisplayInterface::viewDisplayOnSet(u32 view, bool on) {
    // 0x6D8F80
    if (View* v = view < kViewCount ? viewMutable(view) : nullptr) v->displayOn = on;
}

size_t windowView() {
    for (size_t i = 0; i < kViewCount; i++) {
        const View* v = view(i);
        if (v->hasCamera && v->displayFlags != 0xFFFFFFFFu && (v->displayFlags & 0x100)) return i;
    }

    return 0;
}

}  // namespace LyN::Camera
