#include "Motion/game_materials.h"

#include <unordered_map>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"

namespace LyN::Motion {

const LyN::MotionLibrary::Material* GameMaterials::find(u32 id) const {
    const LyN::CollisionObject::GameMaterial& m = LyN::CollisionObject::findMaterial(&list, id);
    if (list.materials.empty() || &m < list.materials.data() || &m >= list.materials.data() + list.materials.size())
        return nullptr;
    return &physics[size_t(&m - list.materials.data())];
}

std::shared_ptr<const GameMaterials> loadGameMaterials(const LyN::BigFile::Library& library, u32 gmlKey) {
    static std::unordered_map<u32, std::shared_ptr<const GameMaterials>> cache;
    if (auto it = cache.find(gmlKey); it != cache.end()) return it->second;
    std::shared_ptr<GameMaterials> out;
    try {
        auto bytes = library.read(gmlKey);
        if (!bytes) throw Gear::LoadError("not in any archive");
        out = std::make_shared<GameMaterials>();
        out->list = LyN::CollisionObject::parseGameMaterialList(LyN::Resource::Resource(std::move(*bytes)));
        for (const LyN::CollisionObject::GameMaterial& g : out->list.materials) {
            LyN::MotionLibrary::Material m;
            m.name = g.name;
            m.friction = g.friction;
            m.queriesFlags = g.queriesFlags;
            m.restitution = g.restitution;
            out->physics.push_back(m);
        }
    } catch (const std::exception& e) {
        Gear::logCoded("MOTION", Gear::Severity::Warning, 9002, "game materials $k%08X (%s): %s", gmlKey,
                       library.nameOf(gmlKey).c_str(), e.what());
        out.reset();
    }

    cache[gmlKey] = out;
    return out;
}

}  // namespace LyN::Motion
