#pragma once

#include <vector>

#include "Gear/Math/Math.h"

// The convex polygon the occluders and the portals are made of (the base library's 0xB72F10, called
// by 0x7607B0, 0x4A5640 and the portal registration 0x50BA70) and its helpers (0xB72850, 0x4A..).
namespace LyN::K3D {

// 0xB72850: the plane through three points, (normal.xyz, d): the cross product of (b - a) and (c - a)
// (0x498B10) normalised (0x498C00), d = -(n . a). A zero cross product gives the zero normal.
struct PlaneEq {
    f32 n[3] = {};
    f32 d = 0;
};

PlaneEq planeThrough3(const Gear::Vec3& a, const Gear::Vec3& b, const Gear::Vec3& c);

// 0xB72F10(out, &count, points, n, weld): the points within `weld` of an earlier one are dropped
// (0x479410), a polygon of fewer than 3 given points is empty, the rest is flattened onto the plane
// of the averaged edge normals about their centre, sorted by angle about that centre (MSVC's qsort
// on a key of the cosine from the first point, descending, 0xB749C0), started from the point least
// along the first point's direction, and every point that does not turn the same way as its
// neighbours is removed (the walk restarts after each removal). Returns the points in order.
std::vector<Gear::Vec3> convexHull(const std::vector<Gear::Vec3>& points, f32 weld);

// The exe's weld distance for polygons (0x38D1B717, 9.99999e-5), shared by 0x7607B0, 0x4A5640 and the portals.
constexpr f32 kPolygonWeld = 9.99999974737875e-05f;

}  // namespace LyN::K3D
