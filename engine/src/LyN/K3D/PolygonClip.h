#pragma once

#include <array>
#include <vector>

#include "Gear/Math/Math.h"

// PolygonClip: the base library's polygon clip (0xB72AD0, 0xB72650), which the sector traversal narrows a portal with
// (0x50B800) and the sun's cascades cut their slice's silhouette with (0x49DA40). A polygon is a list of points; a
// plane is (n, d) and a point is outside it when n.p + d > 0. Built with -ffp-contract=off (scalar SSE, as the exe).
namespace LyN::K3D {

using PolygonPlane = std::array<f32, 4>;

// 0xB72AD0: the part of a polygon on the inner side of a plane (distance <= 0), with a new vertex where an edge
// crosses it (0xB72710: from the previous vertex, by previousDistance / (previousDistance - distance)). `out` is
// emptied first and keeps its storage.
void clipPolygonInto(const std::vector<Gear::Vec3>& polygon, const PolygonPlane& plane, std::vector<Gear::Vec3>& out);

// 0xB72650: the polygon clipped by each of the planes in turn (the exe ping-pongs two 400-point buffers and writes the
// last clip into the caller's)
std::vector<Gear::Vec3> clipPolygonByPlanes(const std::vector<Gear::Vec3>& polygon, const PolygonPlane* planes,
                                            size_t planeCount);

}  // namespace LyN::K3D
