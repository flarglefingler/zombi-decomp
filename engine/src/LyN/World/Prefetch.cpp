#include "World/Prefetch.h"

#include <algorithm>
#include <unordered_set>

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"
#include "World/WorldGroup.h"

// The loader's prefetch of the later slots (the bookkeeping of the idle step 0x613C00 and what it leaves behind).
// Parts, in this order:
//   1. the set: the groups of a state's tree sorted by slot (0x610CB0, 0x612850), built after a load;
//   2. the idle step (0x613C00): the queue first, then the loaded worlds, then the cursor over the set;
//   3. a request (0x614410) and a commit (0x610FD0): what the walk keeps and drops.
// Specs: docs/gameplay/flow/streaming.md 3.1.

namespace LyN::World {

namespace {

template <class T>
bool contains(const std::vector<T>& list, const T& value) {
    return std::find(list.begin(), list.end(), value) != list.end();
}

template <class T>
void eraseValue(std::vector<T>& list, const T& value) {
    list.erase(std::remove(list.begin(), list.end(), value), list.end());
}

}  // namespace

Prefetch::Prefetch(const LyN::BigFile::Library& library, CommittedTest committed)
    : library_(library), committed_(std::move(committed)) {
    // the kit worlds are loaded at the boot (0x45B830: MAP_kit), before any state
    for (u32 world : kitWorlds(library_)) own_.insert(world);
}

// ---- the set ----

void Prefetch::setInsert(u32 key, u32 slot) {
    // 0x610CB0: a group already in the set at the same slot or below stays; one at a higher slot goes and is put in
    // again at the new one; the new place is after the groups whose slot is not above it
    for (size_t i = 0; i < set_.size(); i++) {
        if (set_[i].key != key) continue;
        if (slot >= set_[i].slot) return;

        set_.erase(set_.begin() + std::ptrdiff_t(i));
        break;
    }

    size_t at = 0;
    while (at < set_.size() && set_[at].slot <= slot) at++;
    set_.insert(set_.begin() + std::ptrdiff_t(at), SetEntry{key, slot});
}

void Prefetch::setAddTree(u32 groupKey, std::vector<u32>& visited) {
    // 0x612850: every nested group of the group, at the slot its own entry gives, then the groups under it; (the exe
    // walks the shared subtrees again each time they come up, which finds the same slots)
    if (contains(visited, groupKey)) return;
    visited.push_back(groupKey);

    std::optional<std::vector<u8>> bytes = library_.read(groupKey);
    if (!bytes) return;

    try {
        const WorldGroup group = parseWorldGroup(LyN::Resource::Resource(std::move(*bytes)));
        for (const WorldGroup::Entry& entry : group.entries) {
            if (!entry.group) continue;

            setInsert(entry.key, entry.slot);
            setAddTree(entry.key, visited);
        }
    } catch (const std::exception& error) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9009, "prefetch: world group $k%08X (%s): %s", groupKey,
                       library_.nameOf(groupKey).c_str(), error.what());
    }
}

const std::vector<u32>& Prefetch::worldsOf(u32 groupKey, bool allSlots) {
    auto found = worldsOf_.find({groupKey, allSlots});
    if (found == worldsOf_.end())
        found = worldsOf_.emplace(std::make_pair(groupKey, allSlots), worldsToLoad(library_, groupKey, allSlots)).first;

    return found->second;
}

bool Prefetch::cacheAdd(u32 groupKey) {
    // 0x613930: a group the cache does not hold yet goes in, and says so
    if (contains(cache_, groupKey)) return false;

    cache_.push_back(groupKey);
    return true;
}

void Prefetch::cacheRemove(u32 groupKey) {
    // 0x613AA0
    eraseValue(cache_, groupKey);
}

void Prefetch::stateLoaded(const u32* states, u32 count) {
    states_.assign(states, states + count);
    keepOnCommit(states, count);

    // the state's zombie kit is loaded with it (its slot-0 chain, which the host's loader leaves out: T10)
    for (u32 i = 0; i < count; i++) {
        for (u32 world : zombieKitWorlds(library_, states[i])) own_.insert(world);
    }

    // 0x60F4F0 builds the set once, after a request has cleared it
    if (!set_.empty() || count == 0) return;

    for (u32 i = 0; i < count; i++) setInsert(states[i], 0);

    std::vector<u32> visited;
    for (u32 i = 0; i < count; i++) setAddTree(states[i], visited);

    slotZero_ = 0;
    while (slotZero_ < set_.size() && set_[slotZero_].slot == 0) slotZero_++;

    // 0x613930(the slot-0 groups): the loaded state's own groups are in the cache from the start
    for (u32 i = 0; i < slotZero_; i++) cacheAdd(set_[i].key);

    // `+0x4174 = +0x2C - 1`: one before the first group past slot 0, which the idle step's first branch recognises
    cursor_ = slotZero_ - 1;
}

// ---- the idle step ----

bool Prefetch::isLoaded(u32 worldKey) const {
    // the reader's table (0x611920: `vt+0x28(key)`): the active worlds and the ones the walk loaded
    return known_.count(worldKey) != 0 || own_.count(worldKey) != 0 || (committed_ && committed_(worldKey));
}

void Prefetch::afterLoad() {
    // 0x613C00, the first step after a load (`+0x4174 == +0x2C - 1`)
    for (u32 i = 0; i < slotZero_; i++) eraseValue(carried_, set_[i].key);

    cursor_ = slotZero_;

    // the cache keeps the groups of the new set and no others (0x613AA0); the carried groups the same (0x612670)
    std::vector<u32> setKeys;
    for (const SetEntry& entry : set_) setKeys.push_back(entry.key);

    std::vector<u32> dropped;
    for (u32 key : cache_) {
        if (!contains(setKeys, key)) dropped.push_back(key);
    }

    for (u32 key : dropped) cacheRemove(key);

    std::erase_if(carried_, [&](u32 key) { return !contains(setKeys, key); });

    // The request's reload pass (`+0x4088`: 0x610F30 asks for the state once more) is not mirrored: what it
    // refreshes is the loader's world objects, which the host has none of (docs/deviations.md T80, T260)
    reloadPending_ = false;
}

void Prefetch::gather(Unit& unit) {
    // 0x611D50 with the loader's refresh flag (+0x4084) and an empty queue: 0x611920 over the cache's groups, each
    // world of a group's slot-0 chain that is not loaded (the first goes this cycle's, the others to the queue); one
    // that is loaded and not initialised goes to the loaded list again
    std::vector<u32> wanted;
    for (u32 group : cache_) {
        for (u32 world : worldsOf(group, false)) {
            if (isLoaded(world)) {
                auto known = known_.find(world);
                if (known != known_.end() && !known->second && !contains(loaded_, world)) loaded_.push_back(world);
                continue;
            }

            if (!contains(wanted, world)) wanted.push_back(world);
        }
    }

    if (wanted.empty()) return;

    unit.first = wanted.front();
    queue_.assign(wanted.begin() + 1, wanted.end());
}

std::optional<Prefetch::Unit> Prefetch::idleStep() {
    if (set_.empty() || states_.empty()) return std::nullopt;

    // the queue first (0x613C00: `+0x415C != 0` makes a refresh load that loads the queue's head)
    if (!queue_.empty()) {
        Unit unit;
        unit.kind = Unit::Kind::World;
        unit.key = queue_.front();
        queue_.erase(queue_.begin());
        return unit;
    }

    // then the loaded worlds' initialisation (`+0x416C != 0`, the loader's `+0x408C` mode)
    if (!loaded_.empty()) {
        Unit unit;
        unit.kind = Unit::Kind::Init;
        unit.key = loaded_.front();
        return unit;
    }

    if (cursor_ == slotZero_ - 1) {
        afterLoad();
        return std::nullopt;
    }

    if (cursor_ >= set_.size()) {
        // every group fetched: the carried groups are let go and the set is done with
        carried_.clear();
        set_.clear();
        cursor_ = 0;
        return std::nullopt;
    }

    const u32 group = set_[cursor_].key;
    cursor_++;
    if (!cacheAdd(group)) return std::nullopt;

    eraseValue(carried_, group);

    Unit unit;
    unit.kind = Unit::Kind::Group;
    unit.key = group;
    gather(unit);
    return unit;
}

void Prefetch::unitFinished(const Unit& unit) {
    switch (unit.kind) {
        case Unit::Kind::Group:
            if (unit.first) {
                known_[unit.first] = false;
                loaded_.push_back(unit.first);
            }
            break;

        case Unit::Kind::World:
            known_[unit.key] = false;
            loaded_.push_back(unit.key);
            break;

        case Unit::Kind::Init:
            // 0x60F9B0: the first of the loaded list is initialised and leaves it; 0x60EB90 holds it
            if (!loaded_.empty() && loaded_.front() == unit.key) loaded_.erase(loaded_.begin());

            known_[unit.key] = true;
            if (!contains(held_, unit.key)) held_.push_back(unit.key);
            break;
    }
}

// ---- a request and a commit ----

void Prefetch::requestMade() {
    // 0x614410
    if (!queue_.empty() || !loaded_.empty()) {
        if (cursor_ > slotZero_) {
            // the group in flight stays with the carried ones, out of the cache
            const u32 group = set_[cursor_ - 1].key;
            carried_.push_back(group);
            cacheRemove(group);
        } else {
            for (u32 i = 0; i < slotZero_; i++) {
                carried_.push_back(set_[i].key);
                cacheRemove(set_[i].key);
            }
        }

        queue_.clear();
        loaded_.clear();
    }

    set_.clear();
    cursor_ = 0;
    slotZero_ = 0;
    reloadPending_ = !states_.empty();
}

void Prefetch::loadedReleased() {
    known_.clear();
    held_.clear();
    loaded_.clear();
    queue_.clear();
    cache_.clear();
    carried_.clear();
}

void Prefetch::keepOnCommit(const u32* states, u32 count) {
    // 0x610FD0: the worlds the new tree names in any slot (0x613670) and the worlds of the cache groups' trees stay
    std::unordered_set<u32> keep;
    for (u32 i = 0; i < count; i++) {
        for (u32 world : worldsOf(states[i], true)) keep.insert(world);
    }

    for (u32 group : cache_) {
        for (u32 world : worldsOf(group, true)) keep.insert(world);
    }

    for (u32 group : carried_) {
        for (u32 world : worldsOf(group, true)) keep.insert(world);
    }

    std::erase_if(held_, [&](u32 world) { return keep.count(world) == 0; });
    std::erase_if(loaded_, [&](u32 world) { return keep.count(world) == 0; });

    for (auto known = known_.begin(); known != known_.end();) {
        if (keep.count(known->first))
            ++known;
        else
            known = known_.erase(known);
    }
}

}  // namespace LyN::World
