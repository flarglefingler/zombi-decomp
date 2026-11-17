#pragma once

#include <array>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

#include "Pilot/Geometry.h"

// NavLinks (header): what Pilot's navlinks are made of and where they are kept.
//   PathEndpoint, NavIndex   a request's endpoint and the located point a search fills (used by every Pilot file)
//   NavLinkKey, navLinkHash  the key of a link and the CRC-32 that is the low word of its Pilot id
//   NavLinkDesc, NavLink     what a link is made from, and the link itself, with its two located ends
//   GlobalNavLinksManager    the registry of the links: by Pilot id, by client id and layer, by triangle
// Was: nav_index.h (the endpoint and located-point types), nav_link_id.h (the link key and its hash) and
// global_nav_links_manager.h (the link records and the registry).

namespace LyN::Pilot {

class NavMesh;

// What Pilot locates on its navmeshes and from where: a request's endpoint (0x50 bytes; the labels
// are the navlink side's serializer's, 0x401620: Surface, Backlength, Length, Radius, HintNavIndex,
// Layer, NavlinkType, NavLinkState, PatchType, AreaType, MinHeight, RejectBackface) and the nav index
// a locate fills.
// A triangle id: (mesh index << 16) | triangle; 0xFFFF in either half is none.
constexpr u32 kNoTriangle = 0xFFFFFFFF;

// The defaults 0x401510 gives an endpoint.
constexpr u32 kEndpointAnySurface = 0xFFFFFFFF;            // +0x20: every surface kind
constexpr u64 kEndpointAnyLinkType = 0xFFFFFFFFFFFFFFFF;   // +0x30: every navlink type
constexpr u32 kEndpointAnyLinkState = 0xFFFFFFFF;          // +0x38: every navlink state
constexpr u8 kEndpointAnyArea = 0xFF;                      // +0x45, +0x46: every patch and area type
constexpr u8 kEndpointDefaultFlags = 0x0C;                 // +0x47: the flags with RejectBackface (bit 0) clear
constexpr u32 kNoLinkState = 0xFFFFFFFF;                   // a descriptor's state before its caller sets it (-1)
constexpr f32 kNoRayHit = 3.40282347e+38f;                 // FLT_MAX: a located point's ray distance when none hit

// 0x401510 constructs one; the path object's conversion (0xBC4D90) and the projection (0xBC45B0)
// fill the fields they set.
struct PathEndpoint {
    Vec4 pos;                              // +0
    Vec4 dir{0, 0, -1, 0};                 // +0x10: the search direction (the request's up, negated)
    u32 surface = kEndpointAnySurface;              // +0x20: tested against a mesh's kind (+0x11C)
    f32 backlength = 1.0f;                 // +0x24: how far the near search's segment reaches back
    f32 length = 2.0f;                     // +0x28: how far the ray searches along dir
    f32 radius = 0.5f;                     // +0x2C: how far the near search reaches
    u64 navlinkType = kEndpointAnyLinkType;  // +0x30
    u32 navLinkState = kEndpointAnyLinkState;         // +0x38
    u32 hint = kNoTriangle;                // +0x3C HintNavIndex: the previous path's triangle
    f32 minHeight = 0;                     // +0x40
    u8 layer = 0;                          // +0x44
    u8 patchType = kEndpointAnyArea;                   // +0x45: compared with an area-tested triangle's area type
    u8 areaType = kEndpointAnyArea;                    // +0x46: a mask the triangles' mask byte must share
    u8 flags = kEndpointDefaultFlags;                       // +0x47: bit 0 RejectBackface
};

// A located point (0x40 bytes): the triangle, the point on it, and whether the ray found it inside.
struct NavIndex {
    u32 tri = kNoTriangle;  // +0
    Vec4 posLocal;          // +0x10: in the mesh's frame
    Vec4 pos;               // +0x20: in the world (the same for a static mesh)
    f32 t = kNoRayHit;  // +0x30: how far along the endpoint's ray (FLT_MAX: none)
    bool inside = false;    // +0x34: the ray hit it (the near search's: false)
};

// A navlink's Pilot id, the low word of it: the CRC-32 of a 78-byte key (0x406370 fills it,
// 0x406530 sorts its points and 0x406440 writes it through the byte writer, vtable 0xD23F18;
// the caller 0x44C880 / 0x40EB20). The high word is the two meshes' indices.
struct NavLinkKey {
    const NavMesh* mesh[2];  // the sides' meshes: vt+0x18 (the actor id) and vt+0x24 (+0x118)
    Vec4 point[4];           // side 0's first point, side 1's first, side 0's second, side 1's second
    u32 typeLo = 0, typeHi = 0;
    u32 kind = 0;            // a point link (0) uses the first two points, a segment link (1) all four
    bool oneWay = false;
    u8 layer = 0;
};

u32 navLinkHash(const NavLinkKey& key);

// Pilot::GlobalNavLinksManager (0x5C bytes, constructor 0x41BD30; the exe's singleton
// DAT_00DF8314): the navlinks, a pair of located points the A* may jump between, by their Pilot id
// (+0x34, 1009 buckets), by layer and client id (+0..+0x1C, eight "ClientIDMap"s), and by triangle
// (+0x20, per mesh "MeshLinks": the links leaving each triangle, the departures the A* reads, and
// all that touch it). docs/formats/nav.md 3.7.
// What a navlink is made from (0x170 bytes, constructor 0x401EE0; navigation::Implementation's
// 0xB9A5F0 fills it from the gamecode's descriptor)
struct NavLinkDesc {
    u32 kind = 0;                        // +0
    std::array<PathEndpoint, 4> ends{};  // +0x10: a point link's two ends at 0 and 1
    u32 typeLo = 0, typeHi = 0;          // +0x150, +0x154
    u32 state = kNoLinkState;            // +0x158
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
    const std::vector<NavLink*>* departures(u16 meshIndex, u16 triangle) const;

    size_t count() const { return links_.size(); }

    // Every link, by Pilot id
    const std::map<u64, std::unique_ptr<NavLink>>& all() const { return links_; }

private:
    // The client lists are kept per layer: the eight "ClientIDMap"s, picked by the layer's low three bits
    static constexpr size_t kLayerCount = 8;
    static constexpr int kLayerMask = 7;

    struct MeshLinks {  // 0x3C bytes, 0x41B3D0
        std::unordered_map<u16, std::vector<NavLink*>> departures;  // +0x10
        std::unordered_map<u16, std::vector<NavLink*>> all;         // +0x24
    };

    void detach(NavLink* link);  // 0x41D4A0: off the triangles' lists, order kept

    std::map<u64, std::unique_ptr<NavLink>> links_;                      // +0x34
    std::array<std::unordered_map<u64, std::vector<NavLink*>>, kLayerCount> clients_;  // +0..+0x1C
    std::unordered_map<u16, MeshLinks> meshes_;                           // +0x20
};

}  // namespace LyN::Pilot
