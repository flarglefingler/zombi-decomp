#pragma once

#include "Gear/Core/Types.h"
#include "MotionLibrary/math.h"

// The convex routines' face clipping (docs/formats/motion_library.md 8.4): an incident polygon
// clipped by a reference face's side planes, then the points below the reference plane kept with
// their separations. The polytope pairs (0x894190) and the box pair (0x927D10) share it.
namespace LyN::MotionLibrary {

// A point of a clipped polygon: its position and, in the w lane, a feature id (the incident
// polygon's makers write it: 0x893A20, 0x926FE0; a crossing takes the outside point's)
struct ClipPoint {
    f32 x = 0, y = 0, z = 0;
    u32 w = 0;
};

// A clip plane: the inside is n·p ≤ d
struct ClipPlane {
    Vec3 n;
    f32 d = 0;
};

constexpr u32 kClipMax = 0x80;  // the clip's buffers (0x90F920)

// 0x90F9D0: the polygon clipped by a plane (Sutherland–Hodgman; a distance within 1e−5 counts as
// 0, the inside the distances' sign bit clear), a crossing's point between the two and the feature
// id of the one outside. Returns the output's count.
u32 clipByPlane(ClipPoint* out, const ClipPoint* in, u32 n, const ClipPlane& plane);

// 0x90F920: the polygon clipped by each plane in turn, in place (nothing once fewer than three
// points stay). Returns the count.
u32 clipPolygon(ClipPoint* poly, u32 n, const ClipPlane* planes, u32 planeCount);

// 0x90FC70: the points on or below `plane` (their separations ((p.x·n.x − d) + p.y·n.y) + p.z·n.z,
// a separation's bits as an integer at most 0; 0x90FDF0) compacted with their separations into
// `sep`, a point within 1e−4 of an earlier one replaced by the last (0x9102F0), and with `reduce`
// four kept of more (0x90FED0 along the plane's normal). Returns the count.
u32 filterClipped(f32* sep, ClipPoint* poly, u32 n, const ClipPlane& plane, bool reduce);

}  // namespace LyN::MotionLibrary
