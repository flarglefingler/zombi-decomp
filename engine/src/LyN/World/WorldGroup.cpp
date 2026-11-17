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
#include "Tables/group.h"
#include "Tables/TableModifier.h"
#include "World/World.h"

// WorldGroup (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   WorldGroup.cpp                    (no class of its own)
//   Loading.cpp                       (no class of its own)

namespace LyN::World {

WorldGroup parseWorldGroup(const LyN::Resource::Resource& resource) {
    resource.expectTag("WOG_");
    WorldGroup g;
    LyN::Resource::Reader r(resource.data());
    const u32 count = r.readU32();

    g.placements.resize(count);
    for (WorldGroup::Placement& p : g.placements) {
        p.key = r.readU32();
        for (f32& v : p.offset) v = r.readF32();
    }

    for (const LyN::Resource::Ref& ref : resource.refs()) {
        const u32 kind = ref.role & 3;
        if (kind != 1 && kind != 3) continue;
        g.entries.push_back({ref.key, kind == 3, ref.role >> 2});
    }

    return g;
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
        if (skipKits && (name.rfind("MAP_kit", 0) == 0 || name.find("_kit_ZombiePuppet") != std::string::npos)) return;
        auto bytes = lib.read(key);
        if (!bytes) {
            Gear::logCoded("WORld", Gear::Severity::Error, 9003, "world group $k%08X (%s): not in any archive", key,
                           name.c_str());
            return;
        }

        WorldGroup g = parseWorldGroup(LyN::Resource::Resource(std::move(*bytes)));
        for (const WorldGroup::Entry& e : g.entries) {
            if (e.slot != 0 && !allSlots) continue;  // queued for later streaming
            if (e.group) {
                visit(e.key);
            } else if (seen.insert(e.key).second) {
                worlds.push_back(e.key);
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
            const WorldGroup g = parseWorldGroup(LyN::Resource::Resource(std::move(*bytes)));
            for (const WorldGroup::Entry& e : g.entries) {
                if (!e.group) continue;
                if (lib.nameOf(e.key).find("_kit_ZombiePuppet") != std::string::npos) {
                    for (u32 w : flatten(lib, e.key, false))
                        if (std::find(worlds.begin(), worlds.end(), w) == worlds.end()) worlds.push_back(w);
                } else {
                    visit(e.key);
                }
            }
        } catch (const std::exception& e) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9007, "world group $k%08X (%s): %s", key,
                           lib.nameOf(key).c_str(), e.what());
        }
    };

    visit(groupKey);
    return worlds;
}

const std::vector<KitGroup>& kitGroups(const LyN::BigFile::Library& lib) {
    // (a scene can be built on the loader's worker while the main thread builds another)
    static std::mutex lock;
    static std::unordered_map<const LyN::BigFile::Library*, std::vector<KitGroup>> cache;
    std::lock_guard<std::mutex> guard(lock);

    if (auto it = cache.find(&lib); it != cache.end()) return it->second;
    std::vector<KitGroup>& out = cache[&lib];
    for (u32 worldKey : kitWorlds(lib)) {
        try {
            auto bytes = lib.read(worldKey);
            if (!bytes) continue;
            const World world = parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
            for (u32 key : world.objectKeys) {
                auto obytes = lib.read(key);
                if (!obytes) continue;
                const LyN::Objects::Object o = LyN::Objects::parse(LyN::Resource::Resource(std::move(*obytes)));
                if (o.component(LyN::Objects::kComponentGroup)) out.push_back({worldKey, key});
            }
        } catch (const std::exception& e) {
            Gear::logCoded("WORld", Gear::Severity::Warning, 9008, "kit world $k%08X (%s): %s", worldKey,
                           lib.nameOf(worldKey).c_str(), e.what());
        }
    }

    return out;
}

namespace {

// The objects one world's load makes (zd_WOR_Load's list), with the members of their prefab groups
// (0x7E0D40) and of their tables' object groups (0x7A66B0), each object once. Read once per world.
const std::vector<u32>& worldObjects(const LyN::BigFile::Library& lib, u32 worldKey) {
    static std::mutex lock;
    static std::unordered_map<const LyN::BigFile::Library*, std::unordered_map<u32, std::vector<u32>>> cache;
    std::lock_guard<std::mutex> guard(lock);
    auto& worlds = cache[&lib];

    if (auto it = worlds.find(worldKey); it != worlds.end()) return it->second;
    std::vector<u32>& out = worlds[worldKey];
    auto read = [&](u32 key) -> std::optional<LyN::Resource::Resource> {
        auto bytes = lib.read(key);
        if (!bytes) return std::nullopt;
        return LyN::Resource::Resource(std::move(*bytes));
    };

    try {
        auto wr = read(worldKey);
        if (!wr) return out;
        const World world = parse(worldKey, *wr);
        std::vector<u32> queue(world.objectKeys.rbegin(), world.objectKeys.rend());
        std::unordered_set<u32> seen;
        while (!queue.empty()) {
            const u32 key = queue.back();
            queue.pop_back();
            if (!key || !seen.insert(key).second) continue;
            out.push_back(key);
            try {
                auto r = read(key);
                if (!r) continue;
                const LyN::Objects::Object o = LyN::Objects::parse(*r);
                if (const LyN::Resource::Ref* g = o.component(LyN::Objects::kComponentGroup))
                    if (auto gr = read(g->key))
                        for (const LyN::Objects::Group::Member& m : LyN::Objects::parseGroup(*gr).members)
                            queue.push_back(m.key);
                for (const LyN::Resource::Ref* t : o.components(LyN::Tables::kComponent))
                    if (auto tr = read(t->key))
                        if (const u32 groupKey = LyN::Tables::Modifier::groupKey(*tr))
                            if (auto gr = read(groupKey))
                                for (const LyN::Tables::Group::Object& m : LyN::Tables::parseGroup(*gr).objects)
                                    queue.push_back(m.key);
            } catch (const std::exception& e) {
                Gear::logCoded("WORld", Gear::Severity::Warning, 9002, "object $k%08X (%s): %s", key,
                               lib.nameOf(key).c_str(), e.what());
            }
        }
    } catch (const std::exception& e) {
        Gear::logCoded("WORld", Gear::Severity::Warning, 9003, "world $k%08X (%s): %s", worldKey,
                       lib.nameOf(worldKey).c_str(), e.what());
    }

    return out;
}

}  // namespace

std::unordered_set<u32> loadedObjects(const LyN::BigFile::Library& lib, u32 groupKey, bool includeFixedKits) {
    std::unordered_set<u32> out;
    auto bytes = lib.read(groupKey);
    if (!bytes) return out;
    try {
        if (LyN::Resource::Resource(std::move(*bytes)).tag() != "WOG_") return out;
    } catch (const std::exception&) {
        return out;
    }

    std::vector<u32> worlds = flatten(lib, groupKey, false);
    if (includeFixedKits)
        for (u32 w : kitWorlds(lib)) worlds.push_back(w);
    for (u32 w : worlds)
        for (u32 key : worldObjects(lib, w)) out.insert(key);

    return out;
}

std::vector<u32> kitWorlds(const LyN::BigFile::Library& lib) {
    for (const auto& archive : lib.archives()) {
        for (const LyN::BigFile::Entry& e : archive->entries()) {
            if (e.name.size() == 11 && strncasecmp(e.name.c_str(), "MAP_kit.wog", 11) == 0)
                return flatten(lib, e.key, false);
        }
    }

    return {};
}

void Loading::request(const u32* keys, u32 count) {
    // 0x6E42D0 -> 0x610F30(keys, count, 1, 1): keys[0] the state, the rest the session's kits
    if (count == 0) return;
    if (requested_) requested_(keys[0]);
    if (kits_ && count > 1) kits_(keys + 1, count - 1);
    const u32 state = keys[0];
    if (!states_.empty() && states_[0] == state) {
        // [I] The state is loaded: its kits are the tools' (docs/deviations.md T10), so nothing loads
        status_ = loading::kCommitted;
        committedFrames_ = 0;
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
}

void Loading::cancel(bool) {
    // 0x6E41D0 (0x60E7A0 / 0x60E7D0)
    if (status_ != loading::kCommitted && status_ != loading::kCommitting) {
        status_ = loading::kIdle;
        pending_ = 0;
    }
}

void Loading::frameEnd() {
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
