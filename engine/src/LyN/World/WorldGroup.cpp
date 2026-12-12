#include "World/WorldGroup.h"

#include <strings.h>
#include <algorithm>
#include <functional>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "Gear/Logging/Log.h"
#include "Objects/Object.h"
#include "Tables/TableModifier.h"
#include "World/World.h"

// Reads a world group (.wog), flattens groups into the lists of worlds the game loads, and holds the level state
// loader. Parts, in this order:
//   1. parseWorldGroup: a group's placements, worlds and nested groups;
//   2. worldsToLoad, zombieKitWorlds, kitGroups: the flattened lists of worlds and the kit objects with a prefab group
//      (the flatten helper is shared);
//   3. loadedObjects (with worldObjects) and kitWorlds: the objects a level state's load leaves in the loader's table;
//   4. Loading: the level state loader as the gamecode drives it (request, commitAllow, cancel, frameEnd).
// Was: group.cpp (parseWorldGroup and the flattening functions), loading.cpp (Loading).
// Specs: docs/formats/world.md, docs/levels.md (Streaming).

namespace LyN::World {

namespace {

// A reference's role in a group (see WorldGroup::Entry): `role & kRoleKindMask` says what it is, and
// `role >> kRoleSlotShift` is the streaming slot.
constexpr u32 kRoleKindMask = 3;
constexpr u32 kRoleWorld = 1;
constexpr u32 kRoleGroup = 3;
constexpr u32 kRoleSlotShift = 2;

constexpr const char* kWorldGroupTag = "WOG_";

// Names the flattening looks for (the kit groups hold templates the game clones).
constexpr const char* kKitGroupPrefix = "MAP_kit";
constexpr const char* kZombieKitMarker = "_kit_ZombiePuppet";
constexpr const char* kMapKitFile = "MAP_kit.wog";  // the kit group the boot loads (0x45B830), flattened by kitWorlds
constexpr size_t kMapKitFileLength = 11;  // the length of kMapKitFile

}  // namespace

WorldGroup parseWorldGroup(const LyN::Resource::Resource& resource) {
    resource.expectTag(kWorldGroupTag);
    WorldGroup group;
    LyN::Resource::Reader reader(resource.data());
    const u32 count = reader.readU32();

    group.placements.resize(count);
    for (WorldGroup::Placement& placement : group.placements) {
        placement.key = reader.readU32();
        for (f32& component : placement.offset) component = reader.readF32();
    }

    for (const LyN::Resource::Ref& ref : resource.refs()) {
        const u32 kind = ref.role & kRoleKindMask;
        if (kind != kRoleWorld && kind != kRoleGroup) continue;
        group.entries.push_back({ref.key, kind == kRoleGroup, ref.role >> kRoleSlotShift});
    }

    return group;
}

namespace {

// The slot-0 worlds of a group (or with `allSlots` every slot's), nested groups flattened
// (0x613670, 0x611920), optionally without the kit groups.
std::vector<u32> flatten(const LyN::BigFile::Library& lib, u32 groupKey, bool skipKits, bool allSlots = false) {
    std::vector<u32> worlds;
    std::unordered_set<u32> seen;
    std::function<void(u32)> visit = [&](u32 key) {
        if (!seen.insert(key).second) return;
        const std::string name = lib.nameOf(key);
        if (skipKits && (name.rfind(kKitGroupPrefix, 0) == 0 || name.find(kZombieKitMarker) != std::string::npos)) {
            return;
        }

        auto bytes = lib.read(key);
        if (!bytes) {
            Gear::logCoded("WORld", Gear::Severity::Error, 9003, "world group $k%08X (%s): not in any archive", key,
                           name.c_str());
            return;
        }

        WorldGroup group = parseWorldGroup(LyN::Resource::Resource(std::move(*bytes)));
        for (const WorldGroup::Entry& entry : group.entries) {
            if (entry.slot != 0 && !allSlots) continue;  // queued for later streaming
            if (entry.group) {
                visit(entry.key);
            } else if (seen.insert(entry.key).second) {
                worlds.push_back(entry.key);
            }
        }
    };

    visit(groupKey);
    return worlds;
}

}  // namespace

std::vector<u32> worldsToLoad(const LyN::BigFile::Library& lib, u32 groupKey, bool allSlots) {
    return flatten(lib, groupKey, true, allSlots);
}

std::vector<u32> zombieKitWorlds(const LyN::BigFile::Library& lib, u32 groupKey) {
    std::vector<u32> worlds;
    std::unordered_set<u32> visited;
    std::function<void(u32)> visit = [&](u32 key) {
        if (!visited.insert(key).second) return;
        auto bytes = lib.read(key);
        if (!bytes) return;
        try {
            const WorldGroup group = parseWorldGroup(LyN::Resource::Resource(std::move(*bytes)));
            for (const WorldGroup::Entry& entry : group.entries) {
                if (!entry.group) continue;
                if (lib.nameOf(entry.key).find(kZombieKitMarker) != std::string::npos) {
                    for (u32 worldKey : flatten(lib, entry.key, false))
                        if (std::find(worlds.begin(), worlds.end(), worldKey) == worlds.end()) {
                            worlds.push_back(worldKey);
                        }
                } else {
                    visit(entry.key);
                }
            }
        } catch (const std::exception& error) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9007, "world group $k%08X (%s): %s", key,
                           lib.nameOf(key).c_str(), error.what());
        }
    };

    visit(groupKey);
    return worlds;
}

const std::vector<KitGroup>& kitGroups(const LyN::BigFile::Library& lib) {
    // (a scene can be built on the loader's worker while the main thread builds another)
    static std::mutex lock;
    static std::unordered_map<const LyN::BigFile::Library*, std::vector<KitGroup>> cache;
    {
        std::lock_guard<std::mutex> guard(lock);
        if (auto it = cache.find(&lib); it != cache.end()) return it->second;
    }
    std::vector<KitGroup> out;
    for (u32 worldKey : kitWorlds(lib)) {
        try {
            auto bytes = lib.read(worldKey);
            if (!bytes) continue;
            const World world = parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
            for (u32 key : world.objectKeys) {
                auto objectBytes = lib.read(key);
                if (!objectBytes) continue;
                const LyN::Objects::Object object =
                    LyN::Objects::parse(LyN::Resource::Resource(std::move(*objectBytes)));
                if (object.component(LyN::Objects::kComponentGroup)) out.push_back({worldKey, key});
            }
        } catch (const std::exception& error) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9008, "kit world $k%08X (%s): %s", worldKey,
                           lib.nameOf(worldKey).c_str(), error.what());
        }
    }

    std::lock_guard<std::mutex> guard(lock);
    return cache.try_emplace(&lib, std::move(out)).first->second;
}

namespace {

// The objects one world's load makes (zd_WOR_Load's list), with the members of their prefab groups
// (0x7E0D40) and of their tables' object groups (0x7A66B0), each object once. Read once per world.
const std::vector<u32>& worldObjects(const LyN::BigFile::Library& lib, u32 worldKey) {
    static std::mutex lock;
    static std::unordered_map<const LyN::BigFile::Library*, std::unordered_map<u32, std::vector<u32>>> cache;
    // A kit request on the main thread can overlap a level worker walking
    // another world. Never hold the cache lock across archive I/O or parsing.
    {
        std::lock_guard<std::mutex> guard(lock);
        auto& worlds = cache[&lib];
        if (auto it = worlds.find(worldKey); it != worlds.end()) return it->second;
    }
    std::vector<u32> out;
    auto read = [&](u32 key) -> std::optional<LyN::Resource::Resource> {
        auto bytes = lib.read(key);
        if (!bytes) return std::nullopt;
        return LyN::Resource::Resource(std::move(*bytes));
    };

    try {
        auto worldResource = read(worldKey);
        if (!worldResource) {
            std::lock_guard<std::mutex> guard(lock);
            return cache[&lib].try_emplace(worldKey).first->second;
        }
        const World world = parse(worldKey, *worldResource);
        std::vector<u32> queue(world.objectKeys.rbegin(), world.objectKeys.rend());
        std::unordered_set<u32> seen;
        while (!queue.empty()) {
            const u32 key = queue.back();
            queue.pop_back();
            if (!key || !seen.insert(key).second) continue;
            out.push_back(key);
            try {
                auto objectResource = read(key);
                if (!objectResource) continue;
                const LyN::Objects::Object object = LyN::Objects::parse(*objectResource);
                if (const LyN::Resource::Ref* groupRef = object.component(LyN::Objects::kComponentGroup))
                    if (auto groupResource = read(groupRef->key))
                        for (const LyN::Objects::Group::Member& member :
                             LyN::Objects::parseGroup(*groupResource).members)
                            queue.push_back(member.key);
                for (const LyN::Resource::Ref* tableRef : object.components(LyN::Tables::kComponent))
                    if (auto tableResource = read(tableRef->key))
                        if (const u32 groupKey = LyN::Tables::Modifier::groupKey(*tableResource))
                            if (auto groupResource = read(groupKey))
                                for (const LyN::Tables::Group::Object& member :
                                     LyN::Tables::parseGroup(*groupResource).objects)
                                    queue.push_back(member.key);
            } catch (const std::exception& error) {
                Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", key,
                               lib.nameOf(key).c_str(), error.what());
            }
        }
    } catch (const std::exception& error) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9003, "world $k%08X (%s): %s", worldKey,
                       lib.nameOf(worldKey).c_str(), error.what());
    }

    std::lock_guard<std::mutex> guard(lock);
    return cache[&lib].try_emplace(worldKey, std::move(out)).first->second;
}

}  // namespace

std::unordered_set<u32> loadedObjects(const LyN::BigFile::Library& lib, u32 groupKey, bool includeFixedKits) {
    std::unordered_set<u32> out;
    auto bytes = lib.read(groupKey);
    if (!bytes) return out;
    try {
        if (LyN::Resource::Resource(std::move(*bytes)).tag() != kWorldGroupTag) return out;
    } catch (const std::exception&) {
        return out;
    }

    std::vector<u32> worlds = flatten(lib, groupKey, false);
    if (includeFixedKits)
        for (u32 kitWorld : kitWorlds(lib)) worlds.push_back(kitWorld);
    for (u32 worldKey : worlds)
        for (u32 key : worldObjects(lib, worldKey)) out.insert(key);

    return out;
}

std::vector<u32> kitWorlds(const LyN::BigFile::Library& lib) {
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() == kMapKitFileLength &&
                strncasecmp(entry.name.c_str(), kMapKitFile, kMapKitFileLength) == 0) {
                return flatten(lib, entry.key, false);
            }
        }
    }

    return {};
}

void Loading::setBootState(u32 key) {
    states_ = {key};
    if (prefetch_ && key) prefetch_->stateLoaded(&key, 1);
}

void Loading::setPrefetch(std::unique_ptr<Prefetch> prefetch, std::function<void(const Prefetch::Unit&)> start,
                          std::function<bool()> finished) {
    prefetch_ = std::move(prefetch);
    prefetchStart_ = std::move(start);
    prefetchFinished_ = std::move(finished);
    prefetchUnit_.reset();

    // the state loaded so far (the boot's) is the walk's first
    if (prefetch_ && !states_.empty() && states_[0]) prefetch_->stateLoaded(states_.data(), u32(states_.size()));
}

void Loading::request(const u32* keys, u32 count) {
    // 0x6E42D0 -> 0x610F30(keys, count, 1, 1): keys[0] the state, the rest the session's kits
    if (count == 0) return;

    // 0x614410 first: the walk in flight is dropped (the unit on the loader thread ends by itself, as the cycle that
    // is running does in the exe)
    if (prefetch_) {
        if (prefetchUnit_) prefetch_->unitFinished(*prefetchUnit_);
        prefetchUnit_.reset();
        prefetch_->requestMade();
    }
    if (requested_) requested_(keys[0]);
    if (kits_ && count > 1) kits_(keys + 1, count - 1);
    const u32 state = keys[0];
    if (!states_.empty() && states_[0] == state) {
        // [I] The state is loaded: its kits are the tools' (docs/deviations.md T10), so nothing loads
        status_ = loading::kCommitted;
        committedFrames_ = 0;
        if (prefetch_) prefetch_->stateLoaded(states_.data(), u32(states_.size()));
        return;
    }

    // [I] Another state: loaded at once, the current worlds kept until the commit
    if (!swap_) {
        Gear::logCoded("WORld", Gear::Severity::Error, 9001,
                       "level state $k%08X: another level state can't be loaded (no swap)", state);
        status_ = loading::kLoading;
        return;
    }

    pending_ = state;
    if (begin_) {
        begin_(state);
        status_ = loading::kLoading;
    } else {
        status_ = loading::kLoaded;
    }
}

void Loading::commitAllow() {
    // 0x6E4200 -> the commit (0x60DE30): the swap
    if (status_ != loading::kLoaded) return;
    const u32 state = pending_;
    if (commitStep_) status_ = loading::kCommitting;
    if (!swap_(state)) {
        if (commitStep_ && commitPending_ && commitPending_()) return;
        Gear::logCoded("WORld", Gear::Severity::Error, 9002, "level state $k%08X: the swap failed", state);
        status_ = loading::kLoading;
        return;
    }

    finishCommit();
}

void Loading::finishCommit() {
    const u32 state = pending_;
    pending_ = 0;
    states_ = {state};
    status_ = loading::kCommitted;
    committedFrames_ = 0;
    if (prefetch_) prefetch_->stateLoaded(states_.data(), u32(states_.size()));
}

void Loading::cancel(bool) {
    // 0x6E41D0 (0x60E7A0 / 0x60E7D0)
    // [I] A unit of the prefetch walk ends by itself: the exe's cancel sets the flag the cycle's end reads (+0x4080)
    // and what the walk loaded stays
    if (prefetchUnit_) return;

    if (status_ != loading::kCommitted && status_ != loading::kCommitting) {
        status_ = loading::kIdle;
        pending_ = 0;
    }
}

void Loading::frameEnd() {
    if (prefetchUnit_) {
        // A cycle of the walk on the loader thread: the loader is busy until it ends (0x60DE30 clears +0x4084)
        if (prefetchFinished_ && !prefetchFinished_()) return;

        prefetch_->unitFinished(*prefetchUnit_);
        prefetchUnit_.reset();
        status_ = loading::kIdle;
        return;
    }

    const loading::Status before = status_;
    frameStep();

    // [I] The idle step (0x613C00) comes when the loader was idle through the frame, so that the gamecode's update
    // saw it idle between two cycles and could hand a request
    if (before == loading::kIdle && status_ == loading::kIdle && prefetch_) prefetchStep();
}

void Loading::prefetchStep() {
    // A request can abandon a unit while its worker is still reading.
    // Replacing a live std::async future would join it on the main thread.
    if (prefetchFinished_ && !prefetchFinished_()) return;
    const std::optional<Prefetch::Unit> unit = prefetch_->idleStep();
    if (!unit) return;

    prefetchUnit_ = unit;
    status_ = loading::kLoading;
    if (prefetchStart_) prefetchStart_(*unit);
}

void Loading::frameStep() {
    if (status_ == loading::kCommitting && commitStep_) {
        if (commitStep_()) finishCommit();
        return;
    }

    if (status_ == loading::kLoading && ready_ && ready_(pending_)) {
        status_ = loading::kLoaded;
        return;
    }

    // [I] Committed for the rest of the request's frame and the next one, which the loading manager's
    // update sees it in; idle after that
    if (status_ != loading::kCommitted) return;
    if (committedFrames_++ > 0) {
        status_ = loading::kIdle;
        committedFrames_ = 0;
    }
}

}  // namespace LyN::World
