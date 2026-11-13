#include "k3d/world_visuals.h"

#include <functional>
#include <unordered_set>

#include "ai/instance.h"
#include "core/log.h"
#include "obj/object.h"
#include "wor/group.h"
#include "wor/world.h"

namespace k3d {
namespace {

constexpr int kMaxDepth = 2;  // objects named by objects' values, and what those name

// The tag of a resource file, without parsing it (the 4 bytes at 0x14)
bool isObject(const std::vector<u8>& bytes) {
    return bytes.size() > 0x18 && std::string(reinterpret_cast<const char*>(bytes.data() + 0x14), 4) == "OBJ_";
}

}  // namespace

std::vector<u32> worldVisuals(const big::Library& library, const std::vector<u32>& worldKeys) {
    std::vector<u32> visuals;
    std::unordered_set<u32> seen, visited;
    // An object's visuals, then those of the objects its gamecode instance's values name: the .reflx of a
    // manager lists the objects it spawns from (the heads, the accessories, the templates, which name theirs)
    std::function<void(u32, int)> visit = [&](u32 key, int depth) {
        if (!visited.insert(key).second) return;
        try {
            auto bytes = library.read(key);
            if (!bytes || !isObject(*bytes)) return;
            const obj::Object object = obj::parse(res::Resource(*bytes));
            for (const res::Ref* visual : object.components(obj::kComponentVisual))
                if (seen.insert(visual->key).second) visuals.push_back(visual->key);
            if (depth >= kMaxDepth) return;
            const auto component = ai::findComponent(library, key);
            auto reflx = component && component->reflxKey ? library.read(component->reflxKey) : std::nullopt;
            if (!reflx) return;
            const res::Resource values(std::move(*reflx));
            for (const res::Ref& ref : values.refs()) visit(ref.key, depth + 1);
        } catch (const std::exception&) {
            // (a file that doesn't parse is reported when something loads it)
        }
    };
    for (u32 worldKey : worldKeys) {
        try {
            auto bytes = library.read(worldKey);
            if (!bytes) throw core::LoadError("not in any archive");
            const wor::World world = wor::parse(worldKey, res::Resource(std::move(*bytes)));
            for (u32 objectKey : world.objectKeys) visit(objectKey, 0);
        } catch (const std::exception& e) {
            LOG_WARN("world %08X (%s): %s", worldKey, library.nameOf(worldKey).c_str(), e.what());
        }
    }
    return visuals;
}

std::vector<u32> stateVisuals(const big::Library& library, u32 state) {
    return worldVisuals(library, wor::zombieKitWorlds(library, state));
}

}  // namespace k3d
