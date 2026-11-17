#pragma once

#include <array>
#include <vector>

#include "K3D/Occluder/Occluder.h"

// OccluderSelect: what the visibility manager does with the occluders as a view enters a sector (0x4A1FE0): the
// ones in the sector are gathered (0x4A1E60), pruned against each other (0x4A52E0) and the first
// three become plane groups that the items reached through that sector are tested against.
// The plane groups' tests (sphere 0xB65A20, box 0xB70D30) are here too, because they read nothing but the groups.
// Was: occluder_select.h / occluder_select.cpp (only renamed: not merged with Occluder, whose header this one
// includes and which would have to include this one back).
// docs/formats/world.md (Occluders).
namespace LyN::K3D {

// One occluder's planes as a group (0x4A3960): an item whose volume lies behind every plane of one is hidden
struct PlaneGroup {
    std::vector<std::array<f32, 4>> planes;
};

// The planes of the volume a sector is reached through, as 0x4A5B70 reads them (the first `skip` don't clip)
struct VolumePlanes {
    const std::vector<std::array<f32, 4>>* planes = nullptr;
    u8 skip = 0;
};

// 0x4A1E60: the list holds at most 25 (the test is for fewer than 0x19 before gathering)
constexpr size_t kMaxGathered = 25;
constexpr size_t kMaxKept = 15;   // 0x4A52E0 keeps at most 15
constexpr size_t kMaxGroups = 3;  // 0x4A1FE0 hands 3 to the volume

// 0x4A1E60: the sector's occluders that touch the volume and project into the view (0x4A5B70, 0x4A4820),
// inserted into `list` by key, largest first, the list kept to 25. Nothing is gathered when the view
// looks steeply up or down (the forward axis's z beyond 0.9). `stamp` is the manager's pass count
// (+0x34), which each sector entry advances so that an occluder is gathered once per entry.
void gatherOccluders(const OcclusionView& view, const std::vector<Occluder*>& inSector, const VolumePlanes& volume,
                     u32 stamp, std::vector<Occluder*>& list);

// 0x4A52E0: the list pruned. The ones that narrow others are merged (up to 50 passes; only when the
// device allows it), the ones inside another's strip dropped, planes built (0x4A4C80) and the screen
// area counted (0x4A3A40: those with none are dropped), sorted by area, largest first, cut to 15; of
// the first three, one that covers the whole screen (area above 3.999) keeps only its first plane.
void selectOccluders(const OcclusionView& view, std::vector<Occluder*>& list);

// 0x4A1FE0's occluder half for one sector entry: gather and prune into `list` (when it holds fewer
// than 25), and the groups of its first three (0x4A3960; only a sector that gathers occluders: its
// flag 0x20 clear). `list` is what the sector hands to the sectors it looks into.
std::vector<PlaneGroup> enterSector(const OcclusionView& view, const std::vector<Occluder*>& inSector,
                                    bool sectorGathers, const VolumePlanes& volume, u32 stamp,
                                    std::vector<Occluder*>& list);

// 0xB65A20, the groups of a sphere test: a group refuses an item that lies behind every one of its planes. A
// plane counts as passed when the sphere's centre is outside it or the sphere reaches outside it (the products
// summed (n.x c.x + n.z c.z) + (n.y c.y + w)). The sphere is hidden when some group has no plane passed.
bool groupsHideSphere(const std::vector<PlaneGroup>& groups, Gear::Vec3 center, f32 radius);

// The same for a box (0xB70D30): a plane is passed unless the box's centre is not above it and the box's reach along
// its normal (`reach(plane)`) does not carry it above (docs/formats/world.md, The volume test)
template <class Reach>
bool groupsHideBox(const std::vector<PlaneGroup>& groups, Gear::Vec3 center, Reach reach) {
    for (const PlaneGroup& group : groups) {
        bool passed = false;
        for (const auto& plane : group.planes) {
            const f32 centerDistance = (plane[0] * center.x + plane[2] * center.z) + (plane[1] * center.y + plane[3]);
            if (!(centerDistance <= 0.0f && reach(plane) <= -centerDistance)) {
                passed = true;
                break;
            }
        }

        if (!passed) return true;
    }

    return false;
}

// The oriented box of an item (a centre and half-extents in its space under `world`, 0xB70D30): its centre moved by
// the matrix ((r0.x c.x + r3.x) + r1.x c.y) + r2.x c.z and its axes the matrix's rows times the half-sizes
bool groupsHideOrientedBox(const std::vector<PlaneGroup>& groups, const Gear::Mat4& world, Gear::Vec3 center,
                           Gear::Vec3 halfExtents);

}  // namespace LyN::K3D
