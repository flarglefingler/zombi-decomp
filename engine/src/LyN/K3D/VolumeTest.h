#pragma once

#include <array>
#include <vector>

#include "Gear/Types.h"
#include "Gear/Math/Math.h"
#include "K3D/Occluder/OccluderSelect.h"

// VolumeTest: what a render instance's bounding volume answers when a view's collection asks whether it is inside
// the volume a sector was reached through (0x47D820 calls the volume object's vt+0x24 with the item's matrix, the
// pair's hull record and plane groups, the far distance and the camera's near plane). Three classes answer it:
// the sphere (0xB65A20), the box (0xB70D30) and the cone of a spot light (0xB79080). Each tests the volume against
// the hull's planes (a plane the volume lies wholly outside of refuses it), then against the far distance along the
// near plane (the item is refused when it lies wholly behind the near plane shifted by the far distance), then
// against the plane groups (refused when it lies behind every plane of one group). The numbers are the exe's SSE
// summation order, checked to the decision under the emulator (tools/occluder_golden.py kinds F, Q, K; `zd_dump
// --check-occluders`). Specified in docs/formats/world.md (The volume test).
namespace LyN::K3D {

using PlaneList = std::vector<std::array<f32, 4>>;

// A spot light's cone, as the volume class makes it from its far distance and angle (0xB781C0: +0x10 the length,
// +0x20 length x cos, +0x18 length x sin, +0x1C the end disc's radius): the apex, the disc at the shoulder and the
// disc at the end
struct ConeShape {
    f32 length = 0;
    f32 shoulderDistance = 0;
    f32 shoulderRadius = 0;
    f32 endRadius = 0;

    static ConeShape make(f32 length, f32 angle);
};

// A render instance's bounding volume with the matrix it is carried by (the item's: +0x20)
struct CullVolume {
    enum class Kind : u8 { None, Box, Sphere, Cone };

    Kind kind = Kind::None;
    Gear::Mat4 world;         // the item's matrix (rows as Gear::Mat4 keeps them)
    Gear::Vec3 center, half;  // a box's centre and half-size, or a sphere's centre, in the volume's space
    f32 radius = 0;           // a sphere's, which the matrix does not scale
    ConeShape cone;

    static CullVolume box(const Gear::Mat4& world, Gear::Vec3 center, Gear::Vec3 half);
    static CullVolume sphere(const Gear::Mat4& world, Gear::Vec3 center, f32 radius);
    static CullVolume spot(const Gear::Mat4& world, const ConeShape& cone);
};

// 0xB70D30's volume half: the box's centre and axes through the matrix against each plane of the hull, then the far
// distance along the near plane. (The groups are groupsHideOrientedBox.)
bool boxInsidePlanes(const PlaneList& planes, const Gear::Mat4& world, Gear::Vec3 center, Gear::Vec3 half,
                     const std::array<f32, 4>& nearPlane, f32 farDistance);

// 0xB65A20's volume half, for a sphere whose centre is already in the world
bool sphereInsidePlanes(const PlaneList& planes, Gear::Vec3 worldCenter, f32 radius,
                        const std::array<f32, 4>& nearPlane, f32 farDistance);

// The sphere's centre through the matrix, in the exe's order (0xB65A20)
Gear::Vec3 sphereWorldCenter(const Gear::Mat4& world, Gear::Vec3 center);

// 0xB79080's volume half: the apex and the two discs (centres along the matrix's +Y row, radii times the length of its
// cross product with the plane's normal) against each plane, then the far distance
bool coneInsidePlanes(const PlaneList& planes, const Gear::Mat4& world, const ConeShape& cone,
                      const std::array<f32, 4>& nearPlane, f32 farDistance);

// 0xB79080's groups: the cone is hidden when some group has no plane the cone's highest point is above
bool groupsHideCone(const std::vector<PlaneGroup>& groups, const Gear::Mat4& world, const ConeShape& cone);

// The whole test of the volume's class (planes, far distance, groups)
bool volumeAccepted(const CullVolume& volume, const PlaneList& planes, const std::vector<PlaneGroup>& groups,
                    const std::array<f32, 4>& nearPlane, f32 farDistance);

}  // namespace LyN::K3D
