// What --minimap-lag prints: where the minimap's icons were placed against where the same frame's camera puts them.
//   minimapLagStart   taps CAM_View3Dto2D (LyN/Camera/View.h): every projection into view 1 (the minimap's) the
//                     gamecode makes in a frame is kept with the point it was given and the place it got
//   minimapLagCheck   after the frame (the object pass, the preparation that gives view 1 the minimap camera's
//                     matrix, the flush), projects each kept point again through view 1 as the frame ended (end-)
//                     and as it began, which is what the picture in picture is drawn from (drawn-), and prints the
//                     largest differences from the places the gamecode gave
// A difference from the drawn plan is an icon that sits where the plan was a frame ago: the lag the live report
// describes (a fast turn shifts the icons, which settle when the camera stops). Specified by docs/gameplay/minimap.md 4.2 (The icons'
// places); the check is tools/check_minimap_lag.py (regress case `minimap_lag`).

#include <cmath>
#include <vector>

#include "Tools/Play/HeadlessRun.h"

namespace Host::Tools {

namespace {

constexpr f32 kRadiansToDegrees = 57.29578f;  // the line prints the camera's banking in degrees
constexpr f32 kBehindCamera = 1.0e9f;  // CAM_View3Dto2D's 2^31 for a point behind the camera: not compared
constexpr i64 kMinimapView = 1;  // the minimap's view (CAM_View3Dto2D(1), 0x101EAF60)

struct Projection {
    Gear::Vec3 point;
    Gear::Vec3 placed;
};

std::vector<Projection> g_projections;

void tap(i64 viewport, const Gear::Vec3& position, const Gear::Vec3& projected) {
    if (viewport == kMinimapView) g_projections.push_back({position, projected});
}

}  // namespace

void HeadlessRun::minimapLagStart() { LyN::Camera::projectionTapSet(&tap); }

void HeadlessRun::minimapLagCheck(u32 frame) {
    const f32& dt = dt_;
    const LyN::Camera::View* minimapView = LyN::Camera::view(u32(kMinimapView));
    if (!minimapView) return;

    // The minimap camera's banking is the player's sight (docs/gameplay/minimap.md 4.3): its angle is how far the
    // plan has turned
    const Gear::Vec3 banking = {minimapView->matrix.at(0, 2), minimapView->matrix.at(1, 2),
                                minimapView->matrix.at(2, 2)};
    const f32 turn = std::atan2(banking.y, banking.x) - std::atan2(minimapLagLastSight.y, minimapLagLastSight.x);
    minimapLagLastSight = banking;

    // Each kept point through view 1 as the frame ends (the camera the preparation gave it: the plan's own, as the
    // object pass leaves it) and through the matrix the picture in picture is drawn from (LyN::Camera::displayMatrix:
    // the view as the frame began, T363, which is also what the gamecode projected through during the pass)
    LyN::Camera::View* view = LyN::Camera::viewMutable(u32(kMinimapView));
    const Gear::Mat4 current = view->matrix;
    f32 endX = 0.0f;
    f32 endY = 0.0f;
    f32 drawnX = 0.0f;
    f32 drawnY = 0.0f;
    u32 compared = 0;
    for (const Projection& projection : g_projections) {
        Gear::Vec3 atEnd;
        Gear::Vec3 drawn;
        LyN::Camera::CAM_View3Dto2D(kMinimapView, &projection.point, &atEnd);
        view->matrix = LyN::Camera::displayMatrix(*view);
        LyN::Camera::CAM_View3Dto2D(kMinimapView, &projection.point, &drawn);
        view->matrix = current;
        if (projection.placed.x > kBehindCamera || atEnd.x > kBehindCamera || drawn.x > kBehindCamera) continue;

        compared++;
        endX = std::fmax(endX, std::fabs(atEnd.x - projection.placed.x));
        endY = std::fmax(endY, std::fabs(atEnd.y - projection.placed.y));
        drawnX = std::fmax(drawnX, std::fabs(drawn.x - projection.placed.x));
        drawnY = std::fmax(drawnY, std::fabs(drawn.y - projection.placed.y));
    }

    const u32 calls = u32(g_projections.size());
    g_projections.clear();
    if (!calls) return;

    f32 turned = turn * kRadiansToDegrees;
    if (turned > 180.0f) turned -= 360.0f;
    if (turned < -180.0f) turned += 360.0f;

    std::printf("%6u %7.3f minimap-lag calls %u compared %u end-dx %.6f end-dy %.6f drawn-dx %.6f drawn-dy %.6f "
                "banking-turn %.4f\n",
                frame, frame * dt, calls, compared, endX, endY, drawnX, drawnY, turned);
}

}  // namespace Host::Tools
