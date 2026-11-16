#include "K3D/world_visuals.h"

#include <cstdlib>
#include <functional>
#include <optional>
#include <unordered_set>

#include "AiNative/Instance.h"
#include "Gear/Logging/Log.h"
#include "Objects/Object.h"
#include "Tables/group.h"
#include "Tables/TableModifier.h"
#include "Tables/shape.h"
#include "World/WorldGroup.h"
#include "World/World.h"
#include "Gear/Logging/DebugSwitches.h"

namespace LyN::K3D {
namespace {

constexpr int kMaxDepth = 2;  // objects named by objects' values, and what those name

// The tag of a resource file, without parsing it (the 4 bytes at 0x14)
bool isObject(const std::vector<u8>& bytes) {
    return bytes.size() > 0x18 && std::string(reinterpret_cast<const char*>(bytes.data() + 0x14), 4) == "OBJ_";
}

// The objects a table's shapes pick from its group: the parts of the outfits it makes (.tbl, component class 7),
// each once, in the order the shapes name them
std::vector<u32> tableParts(const LyN::BigFile::Library& library, const LyN::Resource::Resource& table) {
    std::optional<LyN::Tables::Group> group;
    std::optional<LyN::Tables::ShapeTable> shapes;
    for (const LyN::Resource::Ref& ref : table.refs()) {
        auto bytes = library.read(ref.key);
        if (!bytes || bytes->size() < 0x18) continue;
        const std::string tag(reinterpret_cast<const char*>(bytes->data() + 0x14), 4);
        if (tag == "GRP_")
            group = LyN::Tables::parseGroup(LyN::Resource::Resource(std::move(*bytes)));
        else if (tag == "SHP_")
            shapes = LyN::Tables::parseShapeTable(LyN::Resource::Resource(std::move(*bytes)));
    }

    std::vector<u32> parts;
    if (!group) return parts;
    std::unordered_set<u32> seen;
    auto add = [&](u32 id) {
        const int at = group->find(id);
        if (at >= 0 && seen.insert(group->objects[size_t(at)].key).second)
            parts.push_back(group->objects[size_t(at)].key);
    };

    if (shapes) {
        for (const LyN::Tables::Shape& shape : shapes->shapes)
            for (const LyN::Tables::Shape::Entry& entry : shape.entries) add(entry.object);
    } else {
        for (const LyN::Tables::Group::Object& object : group->objects) add(object.id);
    }

    return parts;
}

}  // namespace

std::vector<u32> worldVisuals(const LyN::BigFile::Library& library, const std::vector<u32>& worldKeys,
                              bool withOutfits) {
    std::vector<u32> visuals;
    std::unordered_set<u32> seen, visited;

    // An object's visuals, then those of the objects its gamecode instance's values name: the .reflx of a
    // manager lists the objects it spawns from (the heads, the accessories, the templates, which name theirs)
    std::function<void(u32, int)> visit = [&](u32 key, int depth) {
        if (!visited.insert(key).second) return;
        try {
            auto bytes = library.read(key);
            if (!bytes || !isObject(*bytes)) return;
            const LyN::Objects::Object object = LyN::Objects::parse(LyN::Resource::Resource(*bytes));
            for (const LyN::Resource::Ref* visual : object.components(LyN::Objects::kComponentVisual))
                if (seen.insert(visual->key).second) visuals.push_back(visual->key);

            // An outfit's parts: the visuals of the objects its table's shapes name
            if (withOutfits) {
                for (const LyN::Resource::Ref* table : object.components(LyN::Tables::kComponent)) {
                    auto tableBytes = library.read(table->key);
                    if (!tableBytes) continue;
                    for (u32 partKey : tableParts(library, LyN::Resource::Resource(std::move(*tableBytes)))) {
                        auto partBytes = library.read(partKey);
                        if (!partBytes || !isObject(*partBytes)) continue;
                        const LyN::Objects::Object part = LyN::Objects::parse(LyN::Resource::Resource(*partBytes));
                        for (const LyN::Resource::Ref* visual : part.components(LyN::Objects::kComponentVisual))
                            if (seen.insert(visual->key).second) visuals.push_back(visual->key);
                    }
                }
            }

            if (depth >= kMaxDepth) return;
            const auto component = LyN::AiNative::findComponent(library, key);
            auto reflx = component && component->reflxKey ? library.read(component->reflxKey) : std::nullopt;
            if (!reflx) return;
            const LyN::Resource::Resource values(std::move(*reflx));
            for (const LyN::Resource::Ref& ref : values.refs()) visit(ref.key, depth + 1);
        } catch (const std::exception&) {
            // (a file that doesn't parse is reported when something loads it)
        }
    };

    for (u32 worldKey : worldKeys) {
        try {
            auto bytes = library.read(worldKey);
            if (!bytes) throw Gear::LoadError("not in any archive");
            const LyN::World::World world = LyN::World::parse(worldKey, LyN::Resource::Resource(std::move(*bytes)));
            for (u32 objectKey : world.objectKeys) visit(objectKey, 0);
        } catch (const std::exception& e) {
            Gear::logCoded("K3D", Gear::Severity::Warning, 9010, "world $k%08X (%s): %s", worldKey,
                           library.nameOf(worldKey).c_str(), e.what());
        }
    }

    return visuals;
}

std::vector<u32> stateVisuals(const LyN::BigFile::Library& library, u32 state) {
    static const bool outfits = Gear::switchGet("ZD_PREWARM_OUTFITS") != nullptr;
    return worldVisuals(library, LyN::World::zombieKitWorlds(library, state), outfits);
}

}  // namespace LyN::K3D
