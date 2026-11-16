#include "World/WorldGroup.h"

#include <strings.h>

#include <algorithm>
#include <functional>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "Gear/Logging/Log.h"
#include "Objects/group.h"
#include "Objects/Object.h"
#include "Tables/group.h"
#include "Tables/TableModifier.h"
#include "World/World.h"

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

}  // namespace LyN::World
