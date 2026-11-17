#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "K3D/Lights.h"
#include "K3D/ObjectVolume.h"
#include "Resource/ResourceContainer.h"

// The occluder modifier (.occ, tag OCC, component class 35; vtable 0xCA4DE0, loaded by the
// serializer reflection of the class, the body read here is the one the shipped files have):
// a polygon of three or four points, in the object's space. docs/formats/world.md (Occluders).
namespace LyN::K3D {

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

}  // namespace LyN::K3D
