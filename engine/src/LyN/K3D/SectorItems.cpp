#include "K3D/SectorItems.h"

#include <algorithm>

#include "K3D/Visibility.h"

namespace LyN::K3D {

static_assert(SectorItems::kArrayCount == kSectorTableSize);
static_assert(SectorItems::kArrayMask == kSectorIndexMask);

// 0x4A1CC0 (the sector array's add, behind the sector's vt+8 = 0x4A2500): the position of a new item by its distance
size_t SectorItems::insertionIndex(const std::vector<Entry>& array, f32 distance) {
    const size_t count = array.size();
    if (count == 0) return 0;

    if (distance <= array.front().distance) return 0;  // before the first when not greater than it
    if (!(distance < array.back().distance)) return count;  // after the last when not less than it

    // a binary search between the first and the last: an equal one goes before the one the search meets
    size_t low = 0;
    size_t high = count - 1;
    if (1 < high) {
        do {
            const size_t middle = (high + low) >> 1;
            size_t nextHigh = middle;
            if (array[middle].distance <= distance) {
                low = middle;
                nextHigh = high;
                if (distance <= array[middle].distance) return middle;
            }

            high = nextHigh;
        } while (low + 1 < high);
    }

    return low + 1;
}

void SectorItems::insert(u16 sector, SectorItemKey item, f32 distance) {
    std::vector<Entry>& array = arrays_[sector & kArrayMask];
    array.insert(array.begin() + std::ptrdiff_t(insertionIndex(array, distance)), Entry{item, distance});
}

// 0x4A2100: the first entry of the item leaves
void SectorItems::erase(u16 sector, SectorItemKey item) {
    std::vector<Entry>& array = arrays_[sector & kArrayMask];
    auto found = std::find_if(array.begin(), array.end(), [item](const Entry& entry) { return entry.item == item; });
    if (found != array.end()) array.erase(found);
}

void SectorItems::place(SectorItemKey item, f32 viewDistance, const SectorList& sectors, const SectorSystem& manager) {
    place(item, viewDistance, sectors.sector, sectors.count, &manager);
}

f32 SectorItems::firstDistance(SectorItemKey item, f32 distance) {
    return distances_.try_emplace(item, distance).first->second;
}

namespace {
void (*lockHook)() = nullptr;  // SectorItems::lockHookSet's
void (*unlockHook)() = nullptr;

// Holds the hooks' lock for a scope
struct HookLock {
    HookLock() {
        if (lockHook) lockHook();
    }

    ~HookLock() {
        if (unlockHook) unlockHook();
    }
};
}  // namespace

void SectorItems::lockHookSet(void (*lock)(), void (*unlock)()) {
    lockHook = lock;
    unlockHook = unlock;
}

void SectorItems::show(const SectorSystem* manager, SectorItemKey item, f32 viewDistance, const SectorList& sectors,
                       bool shown) {
    if (!manager || manager->empty()) return;

    const HookLock lock;
    if (shown) {
        manager->items().place(item, manager->items().firstDistance(item, viewDistance), sectors, *manager);
    } else {
        manager->items().remove(item);
    }
}

// 0x4A3310
void SectorItems::place(SectorItemKey item, f32 viewDistance, const u16* sectors, u32 count,
                        const SectorSystem* manager) {
    std::vector<u16>& memberships = members_[item];

    // the memberships that match the new list from its front, in order, stay (their handles are 0 for a sector's
    // array, so the call that repositions (vt+0x10) is not made)
    size_t kept = 0;
    while (count != 0 && kept < memberships.size() && memberships[kept] == (sectors[0] & kArrayMask)) {
        kept++;
        sectors++;
        count--;
    }

    // the rest of the old memberships are taken out (vt+0xC)
    for (size_t index = kept; index < memberships.size(); index++) erase(memberships[index], item);
    memberships.resize(kept);

    // the new ones the manager has (a sector index below its table's count with a sector in it), in the list's order
    for (u32 index = 0; index < count; index++) {
        const u16 sector = sectors[index];
        if (manager && !manager->registered(sector)) continue;
        if (!manager && sector >= kArrayCount) continue;

        insert(sector, item, viewDistance);
        memberships.push_back(sector);
    }

    // given sectors and left in none: the manager's own container (+0x10), sector 0's
    if (count != 0 && memberships.empty()) {
        insert(0, item, viewDistance);
        memberships.push_back(0);
    }

    if (memberships.empty()) members_.erase(item);
}

// 0x4A25C0: in each of the item's sectors it moves to keep the array sorted. Both walks stop at an equal distance
void SectorItems::distanceChanged(SectorItemKey item, f32 viewDistance) {
    auto member = members_.find(item);
    if (member == members_.end()) return;

    for (u16 sector : member->second) {
        std::vector<Entry>& array = arrays_[sector & kArrayMask];
        size_t index = 0;
        while (index < array.size() && array[index].item != item) index++;
        if (index >= array.size()) continue;

        array[index].distance = viewDistance;
        while (index != 0 &&
               viewDistance < array[index - 1].distance) {  // toward the front while the one before is more
            std::swap(array[index], array[index - 1]);
            index--;
        }

        for (size_t next = index + 1; next < array.size(); next++) {  // then toward the back while the next is less
            if (viewDistance <= array[next].distance) break;

            std::swap(array[next], array[next - 1]);
        }
    }
}

i32 SectorItems::indexOf(u16 sector, SectorItemKey item) const {
    const std::vector<Entry>& array = arrays_[sector & kArrayMask];
    for (size_t index = 0; index < array.size(); index++) {
        if (array[index].item == item) return i32(index);
    }

    return -1;
}

void SectorItems::clear() {
    for (std::vector<Entry>& array : arrays_) array.clear();
    members_.clear();
    distances_.clear();
}

}  // namespace LyN::K3D
