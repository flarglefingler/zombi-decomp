#include "Camera/View.h"

#include <algorithm>
#include <bit>
#include <cmath>

// The viewports of the engine, their natives and the game's viewport in the window: see View.h.
//   View              the CAM_* viewport table (four views) with CAM_ViewFocalSet, CAM_ViewMatrixSet, the matrix
//                     getters, CAM_ViewFlagsSet, CAM_ViewRectSet, CAM_View3Dto2D, CAM_View2Dto3D, View3Dto2DRect
//   Viewport          ratioAspect and displayViewport, the window letterboxed or pillarboxed to a screen ratio
//   DisplayInterface  the views' display fields (viewDisplaySet and its two siblings) and windowView
// Was: View.h / View.cpp (kept its name), display_viewport.h / display_viewport.cpp (came from K3D),
// display_interface.h / display_interface.cpp.
// Specified by docs/formats/postprocess.md (The game's viewport in the window), docs/deviations.md T69, T82, T282.
// Folded together in wave 5 (docs/after-finishing/target-structure.csv); each part keeps its own comments,
// addresses and markers.
//
// This unit is built with -ffp-contract=off (CMakeLists.txt): the aim-snap check compares its projections with the
// exe's own, which does not fuse multiply-adds. No function is cut here, and the header inline functions stay in them.

namespace LyN::Camera {

namespace {
View g_views[kViewCount];

View* at(i64 index) { return index >= 0 && size_t(index) < kViewCount ? &g_views[index] : nullptr; }

// The view the HUD_MENU_COMMANDER stage fits (T282): it is laid on 854 x 480 pixels, the others on the logical display.
constexpr i64 kHudMenuView = 1;
constexpr f32 kHudMenuWidth = 854.0f;
constexpr f32 kHudMenuHeight = 480.0f;
constexpr f32 kLogicalDisplayWidth = 1280.0f;
constexpr f32 kLogicalDisplayHeight = 720.0f;

// The columns of the view's matrix (View::matrix: the camera object's world matrix), also the rows of the
// exe's view block (0x4B5B40: +0x30 X, +0x40 -Z, +0x50 Y, +0x60 the eye)
constexpr int kColumnRight = 0;    // the camera's X axis, what CAM_ViewHorizonGet gives
constexpr int kColumnSight = 1;    // the camera's Y axis, the view direction, what CAM_ViewSightGet gives
constexpr int kColumnBanking = 2;  // the camera's Z axis, up, what CAM_ViewBankingGet gives
constexpr int kColumnEye = 3;      // the translation, the eye, what CAM_ViewPosGet gives

// What CAM_View3Dto2D gives for a point behind the camera (0x48C7A0): x and y both 2^31, z the depth
constexpr f32 kBehindCameraCoordinate = 2147483648.0f;

// View3Dto2DRect (0x48AEA0): the box's corners, and the start of the 2D box's search (0x7F7FFFF8, a few ulps under
// the largest finite f32), which min starts at and max at its negative
constexpr size_t kBoxCornerCount = 8;
constexpr u32 kBoxSearchLimitBits = 0x7F7FFFF8u;

// The viewport's size in pixels and the projection's scale (+0x144) that CAM_View3Dto2D and CAM_View2Dto3D share.
// [I] The host fits view 1 to the 854 × 480 HUD_MENU_COMMANDER stage (T282).
// Other views still use their logical 1280 × 720 display here (T69).
struct ScreenSize {
    f32 width;
    f32 height;
    f32 scale;
};

ScreenSize screenSize(i64 viewport, const View& viewRecord) {
    ScreenSize size;
    size.width = viewport == kHudMenuView ? kHudMenuWidth : kLogicalDisplayWidth;
    size.height = viewport == kHudMenuView ? kHudMenuHeight : kLogicalDisplayHeight;
    size.scale = (size.height * 0.5f) / std::tan(viewRecord.focal * 0.5f);

    return size;
}
}  // namespace

const View* view(size_t index) { return index < kViewCount ? &g_views[index] : nullptr; }

const Gear::Mat4& displayMatrix(const View& view) { return view.submittedMatrix; }
f32 displayFocal(const View& view) { return view.submittedFocal; }
bool displayHasCamera(const View& view) { return view.submittedHasCamera; }

ViewRect viewRect(const f32 fractions[4], u32 displayWidth, u32 displayHeight) {
    // 0x48CDA0: `round(size x fraction + 0.5)` for the position and the size on each axis (the display's size as
    // a float, the sum in x87's extended precision and its round to nearest even: double and nearbyint here)
    auto edge = [](u32 size, f32 fraction) { return i32(std::nearbyint(f64(f32(size)) * f64(fraction) + 0.5)); };

    ViewRect rect;
    rect.x = edge(displayWidth, fractions[0]);
    rect.y = edge(displayHeight, fractions[1]);
    rect.width = edge(displayWidth, fractions[2]);
    rect.height = edge(displayHeight, fractions[3]);

    // A rectangle that runs past the display loses a pixel, and none is empty
    if (displayWidth < u32(rect.x + rect.width)) rect.width -= 1;
    if (displayHeight < u32(rect.height + rect.y)) rect.height -= 1;
    if (rect.width == 0) rect.width = 1;
    if (rect.height == 0) rect.height = 1;

    return rect;
}

ViewProjection viewProjection(const ViewRect& rect, u32 displayWidth, u32 displayHeight) {
    // 0x48C9F0: the focal's projection over the rectangle's own aspect (0xB63BA0 with an aspect of 1, then its
    // `_11` times height over width), its `_11` and `_22` times the rectangle's width over the display's and its
    // height over the display's, and the rectangle's centre's distance from the display's centre in clip space
    // (`_31`: (centre x - Wd / 2) x 2 / Wd; `_32`: (Hd / 2 - centre y) x 2 / Hd, which in the exe's matrix are the
    // terms its depth multiplies)
    const f32 displayW = f32(displayWidth);
    const f32 displayH = f32(displayHeight);
    const f32 width = f32(rect.width);
    const f32 height = f32(rect.height);

    ViewProjection projection;
    projection.aspect = width / height;
    projection.scale[0] = (1.0f / displayW) * width;
    projection.scale[1] = (1.0f / displayH) * height;
    projection.offset[0] = -(displayW * 0.5f - (width * 0.5f + f32(rect.x))) * 2.0f * (1.0f / displayW);
    projection.offset[1] = (displayH * 0.5f - (height * 0.5f + f32(rect.y))) * 2.0f * (1.0f / displayH);

    return projection;
}

void viewsSubmit() {
    for (View& viewRecord : g_views) {
        viewRecord.submittedMatrix = viewRecord.matrix;
        viewRecord.submittedFocal = viewRecord.focal;
        viewRecord.submittedHasCamera = viewRecord.hasCamera;
    }
}
View* viewMutable(size_t index) { return index < kViewCount ? &g_views[index] : nullptr; }

Gear::Vec3 nearestViewPosition(Gear::Vec3 point) {
    // 0x478020: the smallest distance wins, strictly, so the first view at that distance does
    f32 nearest = 3.402822e+38f;
    Gear::Vec3 result{};
    for (const View& viewRecord : g_views) {
        if (!viewRecord.hasCamera) continue;

        const Gear::Vec3 eye{viewRecord.matrix.at(0, kColumnEye), viewRecord.matrix.at(1, kColumnEye),
                             viewRecord.matrix.at(2, kColumnEye)};
        const f32 distance = Gear::length(eye - point);
        if (distance < nearest) {
            nearest = distance;
            result = eye;
        }
    }

    return result;
}

void CAM_ViewFocalSet(i64 viewport, f32 focal) {
    // 0x64A190: below 0.05 gives 0.05, above 2.8 gives 2.8
    if (View* viewRecord = at(viewport)) viewRecord->focal = std::clamp(focal, kFocalMin, kFocalMax);
}

void CAM_ViewMatrixSet(i64 viewport, OBJ* camera) {
    if (View* viewRecord = at(viewport); viewRecord && camera) {
        camera->matrixGetM44(&viewRecord->matrix);
        viewRecord->hasCamera = true;
    }
}

void CAM_ViewPosGet(i64 viewport, Gear::Vec3* out) {
    // 0x64A5A0 (0x615560 for the view, no check)
    if (!out) return;
    const View* viewRecord = at(viewport);
    *out = viewRecord ? Gear::Vec3{viewRecord->matrix.at(0, kColumnEye), viewRecord->matrix.at(1, kColumnEye),
                                   viewRecord->matrix.at(2, kColumnEye)}
                      : Gear::Vec3{};
}

void CAM_ViewBankingGet(i64 viewport, Gear::Vec3* out) {
    // 0x649ED0: the EXE takes the negative of its view's +0x40 column.
    // 0x4B5B40 made that column by negating the source object's Z axis.
    if (!out) return;
    const View* viewRecord = at(viewport);
    *out = viewRecord ? Gear::Vec3{viewRecord->matrix.at(0, kColumnBanking), viewRecord->matrix.at(1, kColumnBanking),
                                   viewRecord->matrix.at(2, kColumnBanking)}
                      : Gear::Vec3{};
}

void CAM_ViewHorizonGet(i64 viewport, Gear::Vec3* out) {
    // 0x64A280 and 0x4B5B40: viewport +0x30 is the source object's X.
    if (!out) return;
    const View* viewRecord = at(viewport);
    *out = viewRecord ? Gear::Vec3{viewRecord->matrix.at(0, kColumnRight), viewRecord->matrix.at(1, kColumnRight),
                                   viewRecord->matrix.at(2, kColumnRight)}
                      : Gear::Vec3{};
}

void CAM_ViewSightGet(i64 viewport, Gear::Vec3* out) {
    // 0x64AA40 and 0x4B5B40: viewport +0x50 is the source object's Y.
    if (!out) return;
    const View* viewRecord = at(viewport);
    *out = viewRecord ? Gear::Vec3{viewRecord->matrix.at(0, kColumnSight), viewRecord->matrix.at(1, kColumnSight),
                                   viewRecord->matrix.at(2, kColumnSight)}
                      : Gear::Vec3{};
}

void CAM_ViewFlagsSet(i64 viewport, i64 set, i64 clear) {
    // 0x64A020 -> 0x6155A0
    if (View* viewRecord = at(viewport)) viewRecord->flags = (viewRecord->flags & ~u32(clear)) | u32(set);
}

void CAM_ViewRectSet(i64 viewport, f32 x, f32 y, f32 w, f32 h) {
    // 0x64A8C0
    if (View* viewRecord = at(viewport)) {
        viewRecord->rect[0] = x;
        viewRecord->rect[1] = y;
        viewRecord->rect[2] = w;
        viewRecord->rect[3] = h;
    }
}

namespace {
// The tool's tap on CAM_View3Dto2D (View.h), none in the game
ProjectionTap g_projectionTap = nullptr;

// CAM_View3Dto2D's body
void projectPoint(i64 viewport, const Gear::Vec3* position, Gear::Vec3* out) {
    // 0x649DF0 -> 0x48C7A0(out, in, 1, 0, 0): the point through the viewport's inverse block (+0x70..+0xAF, made by
    // 0x4B5B40 -> 0x478360 from the view block +0x30: the axes X, -Z, Y and the eye, transposed, the eye carried by
    // -(axis . eye)), then the projection. The exe's order of operations is kept
    View* viewRecord = at(viewport);
    if (!out) return;
    if (!viewRecord || !position || viewRecord->focal <= 0.0f) {
        *out = {0, 0, 0};
        return;
    }

    const Gear::Mat4& matrix = viewRecord->matrix;

    // +0x30: X
    const f32 rightX = matrix.at(0, kColumnRight);
    const f32 rightY = matrix.at(1, kColumnRight);
    const f32 rightZ = matrix.at(2, kColumnRight);

    // +0x40: -Z (the banking's negative)
    const f32 bankingX = -matrix.at(0, kColumnBanking);
    const f32 bankingY = -matrix.at(1, kColumnBanking);
    const f32 bankingZ = -matrix.at(2, kColumnBanking);

    // +0x50: Y (the sight)
    const f32 sightX = matrix.at(0, kColumnSight);
    const f32 sightY = matrix.at(1, kColumnSight);
    const f32 sightZ = matrix.at(2, kColumnSight);

    // 0x478360: the translation row of the inverse, from the negated eye (+0x60)
    const f32 negEyeX = -matrix.at(0, kColumnEye);
    const f32 negEyeY = -matrix.at(1, kColumnEye);
    const f32 negEyeZ = -matrix.at(2, kColumnEye);
    const f32 translationRight = (rightX * negEyeX + negEyeY * rightY) + rightZ * negEyeZ;
    const f32 translationBanking = (bankingX * negEyeX + negEyeY * bankingY) + bankingZ * negEyeZ;
    const f32 translationSight = (sightY * negEyeY + negEyeX * sightX) + sightZ * negEyeZ;

    // The point through the inverse block: the view-space x, y and the depth
    const f32 pointX = position->x;
    const f32 pointY = position->y;
    const f32 pointZ = position->z;
    const f32 x = ((rightY * pointY + pointX * rightX) + rightZ * pointZ) + translationRight;
    const f32 y = ((bankingX * pointX + bankingY * pointY) + bankingZ * pointZ) + translationBanking;
    const f32 depth = ((sightX * pointX + sightY * pointY) + sightZ * pointZ) + translationSight;

    if (!(0.0f < depth)) {
        *out = {kBehindCameraCoordinate, kBehindCameraCoordinate, depth};
        return;
    }

    // 0x48C7A0: scaled by the projection, divided by the depth (the scale first), the centre (+0x20, +0x24) added,
    // the viewport's own offset (+0x18, +0x1C: [I] 0) taken off, divided by the pixel width and height
    const ScreenSize screen = screenSize(viewport, *viewRecord);
    const f32 inverseDepth = 1.0f / depth;
    const f32 scaledX = (screen.scale * x) * inverseDepth;
    const f32 scaledY = inverseDepth * (screen.scale * y);

    *out = {((screen.width * 0.5f + scaledX) - 0.0f) / screen.width,
            ((screen.height * 0.5f + scaledY) - 0.0f) / screen.height, depth};
}
}  // namespace

void projectionTapSet(ProjectionTap tap) { g_projectionTap = tap; }

void CAM_View3Dto2D(i64 viewport, const Gear::Vec3* position, Gear::Vec3* out) {
    // A caller may give the point's own address as the result: the tap gets the point as it was given
    const Gear::Vec3 given = position ? *position : Gear::Vec3{};
    projectPoint(viewport, position, out);
    if (g_projectionTap && position && out) g_projectionTap(viewport, given, *out);
}

void CAM_View2Dto3D(i64 viewport, const Gear::Vec3* in, Gear::Vec3* out) {
    // 0x649D10 -> 0x48C510(out, in, 1, 0, 0, 0): the inverse of CAM_View3Dto2D. A viewport without a
    // camera is not tested in the exe (0x615560 gives the viewport whatever it holds).
    // [I] Zeros for one the engine has no camera or focal for, as CAM_View3Dto2D, and the
    // perspective branch only (the view's flag bit 0 set, +0xB0), which it too takes always
    View* viewRecord = at(viewport);
    if (!out) return;
    if (!viewRecord || !in || viewRecord->focal <= 0.0f) {
        *out = {0, 0, 0};
        return;
    }

    const Gear::Vec3 screenPoint = *in;  // 0x48C510 reads the point before it writes (out may be in)
    const ScreenSize screen = screenSize(viewport, *viewRecord);

    // 0x48C513..0x48C53E: the scale's inverse (0xD250C0 is 1.0), times the depth
    const f32 depthOverScale = screenPoint.z * (1.0f / screen.scale);

    // 0x48C541..0x48C5F1: the pixels (the width and height times x and y; the viewport's own offset +0x18 and
    // +0x1C is [I] 0 here as in CAM_View3Dto2D), the centre (+0x20, +0x24: half the size) off them, times it
    const f32 x = (screen.width * screenPoint.x - screen.width * 0.5f) * depthOverScale;
    const f32 y = (screen.height * screenPoint.y - screen.height * 0.5f) * depthOverScale;
    const f32 depth = screenPoint.z;

    // 0x48C61D..0x48C6A7: through the view's frame (+0x30..+0x6F: rows X, then -Z (CAM_ViewBankingGet takes
    // its negative), Y and the eye), the first row's product with y, then x's, the third's, the eye
    const Gear::Mat4& matrix = viewRecord->matrix;
    *out = {
        (((-matrix.at(0, kColumnBanking)) * y + matrix.at(0, kColumnRight) * x) + matrix.at(0, kColumnSight) * depth) +
            matrix.at(0, kColumnEye),
        (((-matrix.at(1, kColumnBanking)) * y + matrix.at(1, kColumnRight) * x) + matrix.at(1, kColumnSight) * depth) +
            matrix.at(1, kColumnEye),
        (((-matrix.at(2, kColumnBanking)) * y + matrix.at(2, kColumnRight) * x) + matrix.at(2, kColumnSight) * depth) +
            matrix.at(2, kColumnEye)};
}

bool View3Dto2DRect(i64 viewport, Gear::Vec3 lo, Gear::Vec3 hi, const Gear::Mat4& transform, Gear::Vec3* min,
                    Gear::Vec3* max) {
    // 0x48AEA0
    const Gear::Vec3 half{(hi.x - lo.x) * 0.5f, (hi.y - lo.y) * 0.5f, (hi.z - lo.z) * 0.5f};
    const Gear::Vec3 centre{lo.x + half.x, lo.y + half.y, lo.z + half.z};
    const f32 x0 = centre.x - half.x;
    const f32 x1 = centre.x + half.x;
    const f32 y0 = centre.y - half.y;
    const f32 y1 = centre.y + half.y;
    const f32 z0 = centre.z - half.z;
    const f32 z1 = centre.z + half.z;

    // The original's eight: its sixth takes x0 where x1 was meant, so (x0, y0, z1) comes twice and
    // (x1, y1, z0) never (known-bugs #112)
    const Gear::Vec3 corners[kBoxCornerCount] = {{x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {x0, y1, z0},
                                                 {x1, y0, z0}, {x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}};
    const f32 big = std::bit_cast<f32>(kBoxSearchLimitBits);

    *min = {big, big, big};
    *max = {-big, -big, -big};
    i32 shown = 0;
    for (const Gear::Vec3& corner : corners) {
        // The corner through the matrix (0xB65140's 4x4 of the transform block)
        const Gear::Vec3 worldPoint{(transform.at(0, 0) * corner.x + transform.at(0, 1) * corner.y) +
                                        transform.at(0, 2) * corner.z + transform.at(0, 3),
                                    (transform.at(1, 0) * corner.x + transform.at(1, 1) * corner.y) +
                                        transform.at(1, 2) * corner.z + transform.at(1, 3),
                                    (transform.at(2, 0) * corner.x + transform.at(2, 1) * corner.y) +
                                        transform.at(2, 2) * corner.z + transform.at(2, 3)};
        Gear::Vec3 projected;

        CAM_View3Dto2D(viewport, &worldPoint, &projected);
        if (0.0f <= projected.x && projected.x <= 1.0f && 0.0f <= projected.y && projected.y <= 1.0f &&
            0.0f < projected.z)
            shown++;
        if (projected.x - min->x < 0.0f) min->x = projected.x;
        if (projected.y - min->y < 0.0f) min->y = projected.y;
        if (projected.z - min->z < 0.0f) min->z = projected.z;
        if (!(0.0f <= max->x - projected.x)) max->x = projected.x;
        if (max->y - projected.y < 0.0f) max->y = projected.y;
        if (max->z - projected.z < 0.0f) max->z = projected.z;
    }

    return shown != 0;
}

void DisplayInterface::viewDisplaySet(u32 view, u32 value, u32 mask) {
    // 0x6D8FE0: a view below 4 (0x615560)
    if (View* viewRecord = view < kViewCount ? viewMutable(view) : nullptr)
        viewRecord->displayFlags = (viewRecord->displayFlags & ~mask) | value;
}

void DisplayInterface::viewDisplay2Set(u32 view, u32 value, u32 mask) {
    // 0x6D9030
    if (View* viewRecord = view < kViewCount ? viewMutable(view) : nullptr)
        viewRecord->displayFlags2 = (viewRecord->displayFlags2 & ~mask) | value;
}

void DisplayInterface::viewDisplayOnSet(u32 view, bool on) {
    // 0x6D8F80
    if (View* viewRecord = view < kViewCount ? viewMutable(view) : nullptr) viewRecord->displayOn = on;
}

size_t windowView() {
    for (size_t i = 0; i < kViewCount; i++) {
        const View* viewRecord = view(i);
        if (viewRecord->hasCamera && viewRecord->displayFlags != kDisplayAll && (viewRecord->displayFlags & kDisplayTv))
            return i;
    }

    return 0;
}

}  // namespace LyN::Camera

namespace LyN::K3D {

namespace {

// The screen ratio codes of the display object (0x48D240) and the aspects they stand for (0 is free: no aspect)
constexpr u32 kRatioFree = 0;
constexpr u32 kRatio4To3 = 1;
constexpr u32 kRatio2Point4 = 2;
constexpr u32 kRatio16To9 = 3;
constexpr u32 kRatio16To10 = 4;
constexpr u32 kRatio5To4 = 5;
constexpr u32 kRatio1To1 = 6;
constexpr u32 kRatio3To2 = 7;

constexpr f32 kAspect4To3 = 1.3333333f;
constexpr f32 kAspect2Point4 = 2.4f;
constexpr f32 kAspect16To9 = 1.7777778f;
constexpr f32 kAspect16To10 = 1.6f;
constexpr f32 kAspect5To4 = 1.25f;
constexpr f32 kAspect3To2 = 1.5f;
constexpr f32 kAspectUnknownRatio = -1.0f;  // any other code

}  // namespace

f32 ratioAspect(u32 ratio) {
    switch (ratio) {  // 0x48D240
        case kRatioFree:
            return 0.0f;
        case kRatio4To3:
            return kAspect4To3;
        case kRatio2Point4:
            return kAspect2Point4;
        case kRatio16To9:
            return kAspect16To9;
        case kRatio16To10:
            return kAspect16To10;
        case kRatio5To4:
            return kAspect5To4;
        case kRatio1To1:
            return 1.0f;
        case kRatio3To2:
            return kAspect3To2;
        default:
            return kAspectUnknownRatio;
    }
}

Viewport displayViewport(u32 ratio, u32 windowWidth, u32 windowHeight) {
    // 0x48D2D0, in single precision with x87's round to nearest even (std::nearbyint)
    Viewport viewport{0, 0, windowWidth, windowHeight};
    if (ratio == kRatioFree) return viewport;
    const f32 aspect = ratioAspect(ratio);
    const i32 width = i32(windowWidth);
    const i32 height = i32(windowHeight);
    const f32 fitHeight = f32(width) / aspect;  // the height the window's width gives at that aspect

    if (fitHeight < f32(height)) {  // taller than the ratio: bars above and below
        viewport.y = u32(std::nearbyint((f32(height - i32(fitHeight)) + 1.0f) * 0.5f));
        viewport.height = u32(std::nearbyint(fitHeight + 0.5f));
    }

    const f32 fitWidth = f32(height) * aspect;
    if (fitWidth < f32(width)) {  // wider: bars at the sides
        viewport.height = windowHeight;
        viewport.x = u32(std::nearbyint((f32(width - i32(fitWidth)) + 1.0f) * 0.5f));
        viewport.width = u32(std::nearbyint(fitWidth + 0.5f));
    }

    return viewport;
}

}  // namespace LyN::K3D
