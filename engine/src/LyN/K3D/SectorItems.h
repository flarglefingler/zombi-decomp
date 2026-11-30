#pragma once

#include <array>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"

// The sectors' item arrays of K3D_VisibilityManager (0x47BFF0, DAT_00D93DCC): each sector (class 0x4A1B40, vtable
// 0xC6B0F8) keeps the render items registered in it in one array sorted ascending by the item's view distance
// (+0x64). The view's collection walks that array from its low end (0x47D820), so the order of the items of one
// sector, and of equal sort keys in the view's lists, is the arrays' order: docs/formats/render_order.md, section 7 (1).
// Registration is the manager's vt+0x48 (0x47E6F0 -> 0x4A3310): an item's modifier calls it with the object's sector
// list when it shows (0x63F550 flag 1 and the other item classes') and with none when it hides.
namespace LyN::K3D {

class SectorSystem;
struct SectorList;

// One render item, as the arrays know it: the object's key and the component file's key (a visual instance .vii, a
// light .lig, a particle system .par, a lens flare .lns). The exe holds the item's address.
using SectorItemKey = u64;

constexpr SectorItemKey sectorItemKey(u32 objectKey, u32 fileKey) { return (u64(objectKey) << 32) | fileKey; }

// The render item constructor's view distance (0x4D06D0), which every item class but the visual instance keeps
inline constexpr f32 kItemViewDistance = 10000.0f;

class SectorItems {
public:
    // 0x4A3310: the item's memberships take the sector list `sectors` (`count` entries, in order). The memberships
    // that match the front of the new list in order stay where they are; the rest are taken out (0x4A2100) and the
    // new sectors the manager has get the item (0x4A1CC0, by its distance). An item given sectors none of which the
    // manager has goes to sector 0. A count of 0 takes the item out of every sector (0x47E6F0 with `0, 0`).
    // `manager` says which sectors exist (SectorSystem::registered); null: every sector does.
    void place(SectorItemKey item, f32 viewDistance, const u16* sectors, u32 count, const SectorSystem* manager);

    // The same for an object's SectorList, the usual caller (the modifiers' flag 1)
    void place(SectorItemKey item, f32 viewDistance, const SectorList& sectors, const SectorSystem& manager);

    void remove(SectorItemKey item) { place(item, 0, nullptr, 0, nullptr); }

    // The item's view distance (+0x64) as its first run of 0x4D1D70 made it (the object's first update, before it is
    // ever shown: 0x6324A4 sets the update flag 0x10 with the others): later runs (OBJ_UpdateCullingDistance, which no
    // shipped script calls) are not mirrored, so the first value stays. Returns the stored value, storing `distance` if
    // the item has none.
    f32 firstDistance(SectorItemKey item, f32 distance);

    // The item classes' modifiers (0x63F550's flag 1, 0x4DCC80, 0x76D550...): the item is in the object's sectors while
    // the modifier shows it, else in none. `manager` null or without sectors: nothing is kept (every item is
    // collected whatever its sectors)
    static void show(const SectorSystem* manager, SectorItemKey item, f32 viewDistance, const SectorList& sectors,
                     bool shown);

    // The registration changes what the render thread's draw reads (the sector arrays: the collection order of the lights
    // and the view's walk), so the exe's K3D mutators take the device lock when they run in the update (0x47E6F0, 0x480640,
    // docs/after-finishing/render-thread.md 1.5): `show` calls these around its change, waiting out a draw in progress. The
    // host sets them when it makes a render thread (null: no lock).
    static void lockHookSet(void (*lock)(), void (*unlock)());

    // 0x4A25C0 (the sector's vt+0x18): the item's view distance changed; it moves in each sector to keep the array
    // sorted
    void distanceChanged(SectorItemKey item, f32 viewDistance);

    // The item's place in a sector's array: its index, or -1 when it isn't there
    i32 indexOf(u16 sector, SectorItemKey item) const;

    struct Entry {
        SectorItemKey item = 0;
        f32 distance = 0;
    };

    const std::vector<Entry>& array(u16 sector) const { return arrays_[sector & kArrayMask]; }
    bool has(SectorItemKey item) const { return members_.count(item) != 0; }
    void clear();

    // How many sectors the manager keeps (a sector index is one byte: K3D/Visibility.h)
    static constexpr size_t kArrayCount = 256;
    static constexpr u16 kArrayMask = 0xFF;

    // 0x4A1CC0: where a new item of this distance goes in an array sorted ascending: before the first when not
    // greater than it, after the last when not less than it, else by a binary search in which an equal one goes
    // before the one it meets. Public for the golden check (tools/sector_items_golden.py, zd_dump --check-sector-items)
    static size_t insertionIndex(const std::vector<Entry>& array, f32 distance);

private:
    void insert(u16 sector, SectorItemKey item, f32 distance);
    void erase(u16 sector, SectorItemKey item);

    std::array<std::vector<Entry>, kArrayCount> arrays_;
    std::unordered_map<SectorItemKey, std::vector<u16>> members_;  // the item's +0x78 list: its sectors, in order
    std::unordered_map<SectorItemKey, f32> distances_;  // the items' +0x64 as first computed (firstDistance)
};

}  // namespace LyN::K3D
