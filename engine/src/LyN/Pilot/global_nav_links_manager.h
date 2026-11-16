#pragma once

#include <array>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "Pilot/nav_index.h"

// Pilot::GlobalNavLinksManager (0x5C bytes, constructor 0x41BD30; the exe's singleton
// DAT_00DF8314): the navlinks, a pair of located points the A* may jump between, by their Pilot id
// (+0x34, 1009 buckets), by layer and client id (+0..+0x1C, eight "ClientIDMap"s), and by triangle
// (+0x20, per mesh "MeshLinks": the links leaving each triangle, the departures the A* reads, and
// all that touch it). docs/formats/nav.md 3.7.
namespace LyN::Pilot {

// What a navlink is made from (0x170 bytes, constructor 0x401EE0; navigation::Implementation's
// 0xB9A5F0 fills it from the gamecode's descriptor)
struct NavLinkDesc {
    u32 kind = 0;                        // +0
    std::array<PathEndpoint, 4> ends{};  // +0x10: a point link's two ends at 0 and 1
    u32 typeLo = 0, typeHi = 0;          // +0x150, +0x154
    u32 state = 0xFFFFFFFF;              // +0x158
    bool oneWay = false;                 // +0x15C
    u64 clientId = 0;                    // +0x160
    u8 layer = 0;                        // +0x168
    u32 edgeMode = 0;                    // +0x16C: how a segment link's two sides pair (0x401EE0 sets 0)
};

// A navlink (0x1D0 bytes, constructor 0x437650, the allocation tag "NavLink").
struct NavLink {
    // A located end (0xD0 bytes, 0x403D00): the point on its mesh, its triangle
    struct Side {
        Vec4 p0;                // +0: the located point, in the mesh's frame
        Vec4 p1;                // +0x10: a segment link's second point (0 for a point link)
        u32 tri = kNoTriangle;  // +0xC0
    };

    u64 id = 0;           // +0: the Pilot id (the meshes' indices and the geometry's CRC32)
    u32 typeLo = 0;       // +8
    u32 typeHi = 0;       // +0xC
    u64 clientId = 0;     // +0x10: the descriptor's id (a Crossable_Gen's, or a .nav's LyN link's)
    u32 kind = 0;         // +0x18: 0 point to point, 1 segment to segment
    u32 state = 0;        // +0x20: bit 0 enabled, the high 16 bits the gamecode's
    u8 layer = 0;         // +0x24
    u8 flags = 2;         // +0x25: bit 0 one-way (side 0 to side 1 only), bit 1 active (the
                          // constructor's; only NavMeshManager vt+0x88 / 0x8C change it)
    Side side[2];         // +0x30, +0x100
};

class GlobalNavLinksManager {
public:
    // 0x41C150: a link registered: in the main map (false, "Link [0x%016llX] already registered",
    // when its id is held), its client's list on its layer, and its triangles' lists: both ends'
    // "all" lists, side 0's departures, and side 1's unless it's one-way
    bool add(std::unique_ptr<NavLink> link);

    // 0x41C660 (NavMeshManager vt+0x84): every link of a client on a layer removed; false, "Links not
    // found", without any
    bool removeClient(u8 layer, u64 clientId);

    // 0x40A820 (NavMeshManager vt+0x98): a link by its Pilot id
    NavLink* find(u64 id) const;

    // vt+0xA0 (0x40E190): a client's links on a layer, null without any
    const std::vector<NavLink*>* byClient(u8 layer, u64 clientId) const;

    // 0x41D210: the links leaving a triangle, in their order of registration (null for none)
    const std::vector<NavLink*>* departures(u16 meshIndex, u16 tri) const;

    size_t count() const { return links_.size(); }

    // Every link, by Pilot id
    const std::map<u64, std::unique_ptr<NavLink>>& all() const { return links_; }

private:
    struct MeshLinks {  // 0x3C bytes, 0x41B3D0
        std::unordered_map<u16, std::vector<NavLink*>> departures;  // +0x10
        std::unordered_map<u16, std::vector<NavLink*>> all;         // +0x24
    };

    void detach(NavLink* link);  // 0x41D4A0: off the triangles' lists, order kept

    std::map<u64, std::unique_ptr<NavLink>> links_;                      // +0x34
    std::array<std::unordered_map<u64, std::vector<NavLink*>>, 8> clients_;  // +0..+0x1C
    std::unordered_map<u16, MeshLinks> meshes_;                           // +0x20
};

}  // namespace LyN::Pilot
