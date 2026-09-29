#include "wor/group.h"

#include <functional>
#include <unordered_set>

#include "core/log.h"
#include "core/log.h"

namespace wor {

WorldGroup parseWorldGroup(const res::Resource& resource) {
    resource.expectTag("WOG_");
    WorldGroup g;
    res::Reader r(resource.data());
    const u32 count = r.readU32();
    g.placements.resize(count);
    for (WorldGroup::Placement& p : g.placements) {
        p.key = r.readU32();
        for (f32& v : p.offset) v = r.readF32();
    }
    for (const res::Ref& ref : resource.refs()) {
        const u32 kind = ref.role & 3;
        if (kind != 1 && kind != 3) continue;
        g.entries.push_back({ref.key, kind == 3, ref.role >> 2});
    }
    return g;
}

std::vector<u32> worldsToLoad(const big::Library& lib, u32 groupKey) {
    std::vector<u32> worlds;
    std::unordered_set<u32> seen;
    std::function<void(u32)> visit = [&](u32 key) {
        if (!seen.insert(key).second) return;
        const std::string name = lib.nameOf(key);
        if (name.rfind("MAP_kit", 0) == 0 || name.find("_kit_ZombiePuppet") != std::string::npos) return;
        auto bytes = lib.read(key);
        if (!bytes) {
            LOG_WARN("world group %08X (%s): not in any archive", key, name.c_str());
            return;
        }
        WorldGroup g = parseWorldGroup(res::Resource(std::move(*bytes)));
        for (const WorldGroup::Entry& e : g.entries) {
            if (e.slot != 0) continue;  // queued for later streaming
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

}  // namespace wor
