#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Lights.h"
#include "K3D/ObjectVolume.h"
#include "Resource/ResourceContainer.h"

// OccluderFile (header): the .occ modifier file and the convex polygon routine the occluders and the portals share.
//   OccluderFile   the occluder modifier (.occ, tag OCC, class 35): a polygon of three or four points; its welded hull,
//                  its box volume, its polygon in the world, and whether it registers with the visibility manager
//   PlaneEq        the plane through three points (0xB72850) and the plane along a direction through an edge (0xB72780)
//   convexHull     the base library's welded convex polygon (0xB72F10)
// Was: occluder_file.h / occluder_file.cpp, hull.h / hull.cpp. Specified in docs/formats/world.md (Occluders); the hull
// is checked against the exe by tools/occluder_golden.py (zd_dump --check-occluders).

namespace LyN::K3D {

// The occluder modifier (.occ, tag OCC, component class 35; vtable 0xCA4DE0, loaded by the
// serializer reflection of the class, the body read here is the one the shipped files have):
// a polygon of three or four points, in the object's space. docs/formats/world.md (Occluders).
constexpr u32 kComponentOccluder = 35;

struct OccluderFile {
    ModifierHeader header;
    std::vector<Gear::Vec3> points;  // the u8 count and that many vec3 (3 or 4 in the shipped files)

    // 0x7607B0 (the object-space part): the points welded and made convex (0xB72F10 with 0x38D1B717)
    std::vector<Gear::Vec3> hull() const;

    // The volume the modifier gives its object (vt+0x4C, 0x7602E0: +0x38, a box volume 0xB6ECF0 filled
    // by 0x7607B0 from the object-space hull's extremes through 0x75FF90)
    ObjectVolume volume() const;

    // 0x7607B0 (the world part): each hull point carried by the object's matrix (0x479230: the point
    // times the matrix's 3x3 rows, then plus the matrix' translation, 0x498AD0). `world` is the object's matrix
    // as core::Mat4 keeps it (columns), translation in m[12..14].
    std::vector<Gear::Vec3> worldPolygon(const Gear::Mat4& world) const;

    // 0x7606C0: whether the modifier registers its occluder with the visibility manager: more than three
    // welded points (a quad), and the modifier rendered (its header's flag 4 sets the render bit, 0x63EBC0)
    // with its object's visuals shown. A triangle is never registered.
    bool registers(bool objectRendered) const;
};

// Throws core::LoadError.
OccluderFile parseOccluder(const LyN::Resource::Resource& resource);

// The convex polygon the occluders and the portals are made of (the base library's 0xB72F10, called
// by 0x7607B0, 0x4A5640 and the portal registration 0x50BA70) and its helpers (0xB72850, 0x4A..).
// 0xB72850: the plane through three points, (normal.xyz, d): the cross product of (b - a) and (c - a)
// (0x498B10) normalised (0x498C00), d = -(n . a). A zero cross product gives the zero normal.
struct PlaneEq {
    f32 n[3] = {};
    f32 d = 0;
};

PlaneEq planeThrough3(const Gear::Vec3& a, const Gear::Vec3& b, const Gear::Vec3& c);

// 0xB72780: the plane that holds the edge from `start` to `end` and runs along `direction` (the sun's cascade hulls'
// side planes, 0x49DA40): the cross product of the edge (end - start) and the direction (0x498B10) normalised
// (0x498C00), d = -(n . start)
PlaneEq planeAlongDirection(const Gear::Vec3& start, const Gear::Vec3& end, const Gear::Vec3& direction);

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
