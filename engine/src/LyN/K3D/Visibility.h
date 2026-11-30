#pragma once

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "Gear/Types.h"
#include "Gear/Math/Math.h"
#include "K3D/Occluder/OccluderSelect.h"
#include "K3D/SectorItems.h"
#include "K3D/VolumeTest.h"
#include "World/World.h"

// Sector visibility, after K3D_VisibilityManager (0x47BFF0, DAT_00D93DCC): the render side of
// the sectors the *_SECTO worlds define (World/World.h). Each object is placed in up to eight
// sectors when it's added to the world (0x63E1E0); each view starts in the sector around the
// camera, sees further sectors through portals (each narrowing the view to the portal's
// outline) and through its visible list, and draws only the items of the sectors it reached
// whose bounding volume is inside the volume it reached them through (0x47DDD0). Sector 0 holds
// the objects in no sector and is always drawn. Notes: docs/formats/world.md (Sectors).
//
// The file holds, in order: SectorList (the sectors one object is in), WorldBox (a bounding volume as the sector
// queries see it), ViewVolume (a convex volume of outward planes), SectorCamera (what a traversal needs of a view),
// SectorView (one view's result and the item tests against it) and SectorSystem (the manager: the sectors, their
// spatial tree, the portals and the occluders, with the traversal that fills a SectorView). The code is
// Visibility.cpp; the diagnostics print is VisibilityInspect.cpp. Specified in docs/formats/world.md (Sectors).
namespace LyN::K3D {

// How many sectors the manager keeps: a sector index is one byte.
inline constexpr size_t kSectorTableSize = 256;

// A sector index as the per-sector arrays take it: the view's first-pair table is indexed by the index's low byte.
inline constexpr int kSectorIndexMask = 0xFF;

// An object is in at most eight sectors (0x63E1E0: the highest level first, at most 8).
inline constexpr u32 kMaxObjectSectors = 8;

// The sectors a query keeps (0x4A3000, 0x4A2EC0): no caller asks for more than ten.
inline constexpr u32 kMaxQuerySectors = 10;

// The level mask that takes the sectors of every level (a query's `mask`).
inline constexpr u8 kAllLevels = 0xFF;

// The sectors an object is in (mau16_Secto, obj+0x3C, and the count at obj+0x4C). Every object
// starts in sector 0 (0x632250); its lights, visuals and particles are items of these sectors.
struct SectorList {
    u16 sector[kMaxObjectSectors] = {};
    u8 count = 1;

    bool contains(u16 sectorIndex) const {
        for (u8 i = 0; i < count; i++) {
            if (sector[i] == sectorIndex) return true;
        }

        return false;
    }
};

// A bounding volume as the sector tests see it. Every class's test against a sector box goes
// through its world box (sphere 0xB655D0, box 0xB6F050, cone 0xB77D00): a sphere's is its centre
// moved by the object's matrix with the radius unscaled (0xB668D0), a box's the moved centre and
// |M| x half-size (0xB705D0).
struct WorldBox {
    Gear::Vec3 center, half;
    f32 sphere = -1;  // >= 0: a sphere of this radius (half is then its box), for the tree's plane tests (0xB66750)

    // A box's axes, the matrix's times its half-size: the tree's plane tests take its reach along
    // the normal as |n.a0| + |n.a1| + |n.a2| (0xB70060). Unset (oriented false): half's.
    std::array<Gear::Vec3, 3> axes{};
    bool oriented = false;
};

// A convex volume the traversal hands on: planes whose normals point out (a point is inside when
// dot(n, p) + d <= 0).
struct ViewVolume {
    std::vector<std::array<f32, 4>> planes;
    u8 skip = 0;  // the first planes don't clip portals (the camera's near plane, frustum byte 1)
};

// What the traversal needs of a view (0x47D990): the camera position (view+0x150) and its
// frustum (0x47C890, stored by 0x47C670 as the near plane then the four sides).
struct SectorCamera {
    Gear::Vec3 eye;
    ViewVolume frustum;
    f32 nearDistance = 0.05f;  // DAT_00D93D64 (frustum +0xA4): how close to a portal counts as at it
    f32 farDistance = 3000;    // DAT_00D93CA4: 1.05 x the depth from the near to the far plane

    // The volume the view collects with where it is not the frustum: 0x47C670 copies the planes of the record the
    // collecting view's +0x230 points at instead of the frustum's (a sun's cascade: its hull, K3D/SunCascades.h). The
    // near plane that the far distance is measured along stays the frustum's (DAT_00D93D00).
    std::optional<ViewVolume> hull;

    // The view's occlusion state (manager matrices, near plane, direction; K3D/Occluder/Occluder.h). Without
    // it the traversal gathers no occluders.
    const OcclusionView* occlusion = nullptr;

    // From a view-projection with Metal's 0..1 depth: the near plane, then the four sides.
    static SectorCamera fromViewProj(const Gear::Mat4& viewProj, Gear::Vec3 eye, f32 zNear, f32 zFar);
};

// One view's result: the sectors it reached and through which volumes.
struct SectorView {
    // No sectors are loaded or sector culling is off (ZD_NO_SECTORS). A camera outside every
    // sector still tests every sector's items against the view frustum (0x47E0A0 -> 0x47D820).
    bool everything = true;
    std::vector<u16> cameraSectors;  // where the traversal started
    std::vector<ViewVolume> volumes;  // volumes[0] is the camera frustum

    struct Pair {
        u16 sector = 0;
        u32 volume = 0;
        i32 next = -1;  // the sector's next pair

        // The plane groups of the occluders this entry of the sector gathered (0x4A3960, at most 3): an
        // item reached through the pair is refused when it lies behind every plane of one
        std::vector<PlaneGroup> groups;
    };

    std::vector<Pair> pairs;  // in traversal order, at most 1000 (0x47C540)

    std::array<i32, kSectorTableSize> first = [] {  // per sector, its first pair (-1 none)
        std::array<i32, kSectorTableSize> table;
        table.fill(-1);
        return table;
    }();

    std::array<f32, 4> nearPlane{};  // the camera's near plane (DAT_00D93D00), for the far tests
    f32 farDistance = 3000;

    // Whether any of the sectors in the list was reached.
    bool sees(const SectorList& list) const;

    // 0x47D820 for an item with a bounding sphere: in a reached sector, inside the volume it was
    // reached through (0xB65A20: outside a plane by more than the radius, or beyond the far
    // distance, fails), or hidden by a group of the pair's occluder planes.
    bool accepts(const SectorList& list, Gear::Vec3 center, f32 radius) const;

    // The same with a world box (lights whose volume isn't a sphere).
    bool acceptsBox(const SectorList& list, Gear::Vec3 lo, Gear::Vec3 hi) const;

    // 0x47D820 for an item whose bounding volume is a box under the item's matrix (the box volume's
    // vt+0x24, 0xB70D30): the box's centre and half-extents are tested in the box's own space,
    // against each volume plane carried into it, so the box keeps its orientation. `world` is the
    // item's matrix (column-major, its axes in the first three columns' rows as core::Mat4 keeps
    // them), `lo` / `hi` the local box.
    bool acceptsOrientedBox(const SectorList& list, const Gear::Mat4& world, Gear::Vec3 lo, Gear::Vec3 hi) const;

    // The same for a volume object's own centre and half-size (its +0x10 and +0x20: what 0xB70D30 reads, with no
    // min / max round trip): a particle system's item volume (Particles/ParticleVolume.h)
    bool acceptsOrientedVolume(const SectorList& list, const Gear::Mat4& world, Gear::Vec3 center,
                               Gear::Vec3 half) const;

    // The first recorded pair, in traversal order, whose volume holds the item (the one it is collected through:
    // 0x47D820 stamps an item once, so it joins the view's lists at the first pair of its sectors that accepts
    // it, in that sector's own array order); -1 when none does, 0 when the view sees everything.
    i32 firstPair(const SectorList& list, Gear::Vec3 center, f32 radius) const;
    i32 firstPairBox(const SectorList& list, Gear::Vec3 lo, Gear::Vec3 hi) const;

    // The same for a volume object's own centre and half-size through the item's matrix (a particle system's item)
    i32 firstPairOrientedVolume(const SectorList& list, const Gear::Mat4& world, Gear::Vec3 center,
                                Gear::Vec3 half) const;

    // 0x47D820 for an item whose bounding volume is `volume` under the item's matrix (the volume class's vt+0x24: the
    // sphere's 0xB65A20, the box's 0xB70D30, a spot light's cone 0xB79080, K3D/VolumeTest.h), with the item's own far
    // distance (47D820: the view's, or the item's view distance x the view's scale when that is less)
    bool accepts(const SectorList& list, const CullVolume& volume, f32 itemFarDistance) const;
    bool accepts(const SectorList& list, const CullVolume& volume) const { return accepts(list, volume, farDistance); }

    // The first recorded pair whose volume holds it, as firstPair
    i32 firstPair(const SectorList& list, const CullVolume& volume, f32 itemFarDistance) const;
    i32 firstPair(const SectorList& list, const CullVolume& volume) const {
        return firstPair(list, volume, farDistance);
    }

    // The first pair of any of the item's sectors (an item with an infinite volume)
    i32 firstPairAny(const SectorList& list) const;
    size_t visibleSectors() const;
};

class SectorSystem {
public:
    // Registers the worlds' sectors (0x6EB110: a sector index belongs to the last loaded world
    // that has it) and hands them and every world's portals to the visibility manager (0x6028F0).
    void build(const std::vector<LyN::World::World>& worlds);
    bool empty() const { return located_.empty(); }
    size_t sectorCount() const;
    size_t portalCount() const { return portals_.size(); }

    // 0x63E1E0: the sectors of an object with this secto mask and exception table. With a mask,
    // the sectors its bounding volume overlaps, or without one those holding `point` (its
    // position; with control flag 0x800000 the caller passes the volume's centre and no volume);
    // an infinite volume, none. The highest level first, at most 8; then the exceptions remove
    // (negative) or add (positive, when the sector exists) sectors. Nothing left: sector 0.
    // `outside`, when given, tells whether the query ran and found no sector.
    SectorList objectSectors(u8 mask, const std::vector<u16>& exceptions, const WorldBox* bv, bool infinite,
                             Gear::Vec3 point, bool* outside = nullptr) const;

    // 0x602340: ViD_SectoUpdateApply searches with spheres of radius .1, 1, then 10 until
    // it finds a sector, before limiting the actor's list to its requested capacity.
    // (the list of a query's sectors: at most 10, kept on the stack)
    static constexpr size_t kFoundCapacity = 16;  // room for the ten a query keeps [I]
    using Found = Gear::InlineVec<u16, kFoundCapacity>;
    Found applyQuery(Gear::Vec3 point, u32 max) const;

    // 0x600E50: raising a sector also raises the sectors in its au32_Actif list.
    const std::vector<u16>& activeLinks(u16 sector) const;
    bool registered(u16 sector) const { return sector < sectors_.size() && sectors_[sector].used; }

    // 0x4A2D70 (vt+0xAC of the manager, from the occluder modifier's update 0x7606C0): an occluder
    // entered in each of its object's sectors, in the order the objects update. The entries are
    // copied for every view (the exe's are shared and change during it).
    void addOccluder(const Occluder& entry, const SectorList& sectors);
    size_t occluderCount() const { return occluders_.size(); }

    // 0x47D990: the sectors around the camera, then through portals and visible lists.
    void traverse(const SectorCamera& camera, SectorView& out) const;

    // The sectors' item arrays (the sectors' +0 and +4, sorted by view distance): the manager's run-time state, which
    // the modifiers of the item classes change as they show and hide (SectorItems.h). The manager is one object the
    // whole engine reaches through a const pointer, as DAT_00D93DCC is global in the exe, so the arrays are mutable.
    SectorItems& items() const { return items_; }

    std::string name(u16 index) const;

    // "SCT_Parc (3) · 7 of 21 sectors" for the window title and logs
    std::string describe(const SectorView& view) const;

    // Every sector, its box, lists and portals (zd_scene ZD_SECTORS=1).
    void print() const;

private:
    struct Sector {
        bool used = false;
        u16 index = 0;
        std::string name;
        u32 flags = 0;
        u8 levelMask = 1;  // +0xA: 1 << u8_Level
        bool located = false;  // in the spatial tree (0x4A30D0): index >= 1, a volume, not flag 0x40
        bool alwaysListed = false;  // +0xE: flags 0x180
        bool hasBox = false;
        Gear::Vec3 center, half;  // the box volume (0x50DE20)
        std::vector<u16> visible;  // visible links (0x4A3810 -> 0x50C6D0), in list order
        std::vector<u16> active;  // +0x144: sectors raised with this sector (0x600E50)

        struct Link {
            u16 sector;
            u32 portal;
        };

        std::vector<Link> portals;  // +0x38: (the sector on the other side, the portal), in portal order
    };

    struct Portal {
        std::string name;
        std::vector<Gear::Vec3> vertices;  // welded (0xB72F10)
        Gear::Vec3 normal;  // the plane through the first three (0xB72850)
        f32 d = 0;
        Gear::Vec3 center;  // the vertices' average and the farthest one's distance
        f32 radius = 0;
        u16 a = 0, b = 0;  // a: the sector on the positive side (0x4A2C80)
        bool linked = false;
    };

    struct Hit {
        u16 sector;
        bool full;
    };

    // The spatial tree of the located sectors (0x50CD70): a node splits by a plane, the sectors
    // above it (partly) in front, those below (partly) behind; a leaf lists its sectors. The
    // queries find sectors in the leaves' order, which decides which are kept at the caps.
    struct Node {
        bool leaf = true;
        std::array<f32, 4> plane{};
        i32 front = -1, back = -1;
        std::vector<u16> sectors;
    };

    // The worlds' sectors by index, as build() claims them (0x6EB110)
    using SectorTable = std::array<const LyN::World::Sector*, kSectorTableSize>;

    i32 buildTree(const std::vector<u16>& list);

    // The queries' working lists stay on the stack: a query keeps at most twice `max` hits (max <= 10 in every
    // caller) and the sectors are 256.
    static constexpr size_t kHitCapacity = 32;  // twice the ten a query keeps, and room [I]
    using Hits = Gear::InlineVec<Hit, kHitCapacity>;
    using Visited = std::array<u8, kSectorTableSize>;
    Found pointQuery(Gear::Vec3 point, u8 mask, u32 max) const;  // 0x4A3000
    Found boxQuery(const WorldBox& box, u8 mask, u32 max) const;  // 0x4A2EC0
    void boxQueryNode(i32 node, const WorldBox& box, u8 mask, u32 cap, Hits& hits, Visited& visited) const;  // 0x4A2AB0
    Found keepHighest(const Hits& hits, u32 max) const;  // 0x4A28D0

    // The occluders of a view: its working copies, the stamp the manager counts sector entries with (+0x34)
    // and each sector's list of them (the sector's +0xC array)
    struct OccluderPass {
        std::vector<Occluder> work;
        std::array<std::vector<Occluder*>, kSectorTableSize> bySector;
        u32 stamp = 0;
    };

    void traverseSector(u16 sector, u32 volume, bool followVisible, const SectorCamera& camera, SectorView& out,
                        std::vector<u8>& busy, OccluderPass* occluders,
                        std::vector<Occluder*> carried) const;  // 0x4A1FE0
    void traversePortal(u32 portal, u32 volume, u16 dest, const SectorCamera& camera, SectorView& out,
                        std::vector<u8>& busy, OccluderPass* occluders,
                        const std::vector<Occluder*>& carried) const;  // 0x50B800
    bool portalInVolume(const Portal& portal, const ViewVolume& volume, const SectorView& out) const;  // 0x50BE40

    std::array<Sector, kSectorTableSize> sectors_{};
    mutable SectorItems items_;
    std::vector<u16> located_;  // the spatial tree's sectors, by index
    std::vector<Node> tree_;  // tree_[0] the root when there are located sectors
    std::vector<Portal> portals_;
    std::vector<Occluder> occluders_;  // the registered entries, in registration order
    std::array<std::vector<u32>, kSectorTableSize> occluderSectors_{};  // per sector, indices into occluders_
};

}  // namespace LyN::K3D
