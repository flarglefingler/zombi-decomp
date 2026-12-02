#pragma once

// Ours (co-op, docs/after-finishing/coop.md 12.24): where a name tag's point falls in a window. The game draws its frame
// into a viewport of the window at the screen ratio (LyN::K3D::displayViewport, 0x48D2D0: 16:9, letterboxed or
// pillarboxed in a window of another shape), so a point is placed by the view's camera across that rectangle, at its
// aspect, and moved to the rectangle's corner. The status overlay draws the tags there; the headless
// --name-tag-places sets it against the game's own projection (CAM_View3Dto2D) at several window sizes.

#include "Gear/Math/Math.h"

namespace Host::Overlay {

// A view: its eye, its sight, right and up, its vertical field of view (radians) and, when not 0, an aspect of its own
struct TagView {
    Gear::Vec3 position, forward, right, up;
    f32 fovY = 1.0472f;
    f32 aspect = 0;
};

// The point's place in the window's pixels (from the top left) and its depth along the sight; false behind the eye
// (nearer than 0.2 m)
struct TagPlace {
    f32 x = 0, y = 0, depth = 0;
};
bool nameTagPlace(const TagView& view, u32 ratio, u32 width, u32 height, const Gear::Vec3& point, TagPlace* out);

// The window's view as the renderer draws it (the window's view index's camera and field of view, Viewer's
// pcPlayerCamera), or `fallback`'s matrix at 60 degrees when the view has no camera: the columns of the matrix are the
// right, the sight and the up, the last the eye
TagView windowTagView(const Gear::Mat4& fallback);

}  // namespace Host::Overlay
