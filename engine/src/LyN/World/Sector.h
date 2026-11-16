#pragma once

#include <string>
#include <vector>

#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"

// A world's sectors and portals: the block after the render settings in a .wor's section 1
// (0x6EA230, called from zd_WOR_Load when the settings have a version). Only the areas'
// `*_SECTO` worlds have any (11 worlds, 344 sectors, 340 portals); every other world stores an
// empty block. What the engine does with them is K3D/Visibility.h. Format notes:
// docs/formats/world.md (Sectors).
namespace LyN::World {

// Bits of pt_Sec->flags, as 0x6028F0 hands them to the visibility manager.
namespace SectorFlags {
constexpr u32 kUsed = 0x1;           // the sector exists (0x6EB110 registers only these)
constexpr u32 kNoOccluders = 0x20;   // clears the sector's +0xC: it doesn't gather occluders
constexpr u32 kNotLocated = 0x40;    // +0xD: not in the spatial tree, so nothing is found in it by position
constexpr u32 kAlwaysListed = 0x180; // +0xE: a visible list takes it whole, without testing its box
}  // namespace SectorFlags

// One sector (pt_Sec, 0x2C4 bytes in memory). The shipped ones are all axis-aligned boxes
// (u8_VolumeType 0) at level 0 with no sub-sector hierarchy.
struct Sector {
    u16 index = 0;          // u_SectorIndex: 1..255, shared by every loaded world
    std::string name;       // +0 (0x40 bytes)
    u32 flags = 0;          // pt_Sec->flags (+0x40), see SectorFlags
    u8 level = 0;           // pt_Sec->u8_Level (+0x2AC): the visibility manager's level mask is 1 << level
    u8 hierarchy = 0;       // pt_Sec->u8_Hierarchy (+0x2AD): 0 plain, 1 grid, 2 KD tree
    u8 volumeType = 0;      // pt_Sec->u8_VolumeType (+0x2AE): 0 box, 1 convex (8 points), 2 oriented box
    f32 meshHeight = 10;    // pt_Sec->f_SectoMeshHeight (+0x2B0)
    std::vector<u16> visible;  // pt_Sec->au32_Visible (+0x44): the sectors seen from this one, empty slots dropped
    std::vector<u16> active;   // pt_Sec->au32_Actif (+0x144): the sectors kept updating while this one is
    Gear::Vec3 boxMin, boxMax;  // getAABox(): t_Center + t_Min / t_Max (the centre is 0 in every file)
    Gear::Vec3 convex[8];       // getConvex() (volume type 1; none shipped)
};

// A portal between two sectors (mpt_Portals[j], 0x80 bytes in memory): a quad the camera can
// see from one sector into the other.
struct Portal {
    std::string name;       // +0 (0x40 bytes)
    u32 sector1 = 0, sector2 = 0;  // u32_Secto1 / u32_Secto2
    u32 flags = 0;          // u32_Flags (0 in every file; the registration 0x601F70 doesn't read it)
    Gear::Vec3 vertices[4]; // at_Vertex[0..3]
};

struct SectorBlock {
    u32 version = 0;        // 12 in every shipped world
    std::vector<Sector> sectors;
    std::vector<Portal> portals;
};

// Reads the block at the reader (0x6EA230, versions 12 and later; older blocks throw). The
// world's position offset is added to the boxes and portals, like the loader does.
SectorBlock readSectors(LyN::Resource::Reader& r, Gear::Vec3 offset = {});  // throws core::LoadError

}  // namespace LyN::World
