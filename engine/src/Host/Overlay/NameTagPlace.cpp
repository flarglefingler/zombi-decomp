#include "Overlay/NameTagPlace.h"

#include <algorithm>
#include <cmath>

#include "Camera/View.h"
#include "K3D/WorldVisuals.h"

namespace Host::Overlay {

namespace {
constexpr f32 kNearestDepth = 0.2f;  // m: nearer than this along the sight is behind the eye
}

bool nameTagPlace(const TagView& view, u32 ratio, u32 width, u32 height, const Gear::Vec3& point, TagPlace* out) {
    LyN::K3D::Viewport viewport = LyN::K3D::displayViewport(ratio, width, height);
    if (viewport.width == 0 || viewport.height == 0) viewport = {0, 0, width, height};
    const f32 aspect = view.aspect > 0.0f ? view.aspect : f32(viewport.width) / f32(std::max(viewport.height, 1u));
    const f32 tangent = std::tan(view.fovY * 0.5f);

    const Gear::Vec3 d{point.x - view.position.x, point.y - view.position.y, point.z - view.position.z};
    const f32 depth = d.x * view.forward.x + d.y * view.forward.y + d.z * view.forward.z;
    if (depth < kNearestDepth) return false;

    const f32 ndcX = (d.x * view.right.x + d.y * view.right.y + d.z * view.right.z) / depth / (tangent * aspect);
    const f32 ndcY = (d.x * view.up.x + d.y * view.up.y + d.z * view.up.z) / depth / tangent;
    out->x = f32(viewport.x) + (ndcX * 0.5f + 0.5f) * f32(viewport.width);
    out->y = f32(viewport.y) + (0.5f - ndcY * 0.5f) * f32(viewport.height);
    out->depth = depth;
    return true;
}

TagView windowTagView(const Gear::Mat4& fallback) {
    const LyN::Camera::View* windowView = LyN::Camera::view(LyN::Camera::windowView());
    const bool viewCamera = windowView && windowView->hasCamera;
    const Gear::Mat4& matrix = viewCamera ? windowView->matrix : fallback;
    TagView view;
    view.position = {matrix.at(0, 3), matrix.at(1, 3), matrix.at(2, 3)};
    view.forward = {matrix.at(0, 1), matrix.at(1, 1), matrix.at(2, 1)};
    view.right = {matrix.at(0, 0), matrix.at(1, 0), matrix.at(2, 0)};
    // (the up is the right across the sight: the matrix's third column is not it)
    view.up = {view.right.y * view.forward.z - view.right.z * view.forward.y,
               view.right.z * view.forward.x - view.right.x * view.forward.z,
               view.right.x * view.forward.y - view.right.y * view.forward.x};
    if (viewCamera) view.fovY = windowView->focal;
    return view;
}

}  // namespace Host::Overlay
