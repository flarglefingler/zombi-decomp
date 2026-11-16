#include "Motion/hit_surface.h"

#include <unordered_map>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/Material.h"
#include "Motion/geometry.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/physics_body.h"
#include "Motion/physics_entity.h"
#include "Motion/physics_shape.h"
#include "Resource/ResourceContainer.h"

namespace LyN::Motion {

namespace {

const PhysicsShape* shapeOf(PhysicsBody& body, u32 entry) {
    for (const auto& s : body.shapes())
        if (s->entry() == entry) return s.get();
    return nullptr;
}

// 0x6456A0: the element `triangle` is in and its index there, from the elements' triangle counts
bool elementOf(const MeshGeometry& g, u32 triangle, u32& element, u32& local) {
    if (triangle == 0xFFFFFFFFu) return false;
    u32 base = 0;
    for (u32 i = 0; i < g.materialIds.size(); i++) {
        const u32 n = u32(g.materialIds[i].size());
        if (triangle < base + n) {
            element = i;
            local = triangle - base;
            return true;
        }

        base += n;
    }

    return false;
}

}  // namespace

u32 hitSurface(PhysicsBody& body, u32 entry, u32 triangle) {
    // 0x645540
    const PhysicsShape* s = shapeOf(body, entry);
    if (!s || !s->hasData()) return 0;
    if (s->type() != 5) return s->data().soundMaterialId;  // the shape's own (+0x14)
    const Modifier* m = body.entity().owner;
    if (!m) return 0;
    const std::shared_ptr<const MeshGeometry> g = m->meshGeometry(s->data().geoKey);  // the shape's +0x90
    const std::shared_ptr<const std::vector<u32>> sounds = m->surfaceSounds();         // the modifier's +0x48
    if (!g || !sounds) return 0;

    // 0x6457C0: the element's material slot (0 when the triangle isn't found)
    u32 slot = 0, element = 0, local = 0;
    if (elementOf(*g, triangle, element, local)) slot = g->elementMaterials[element];
    slot &= 0xFFFF;

    return slot < sounds->size() ? (*sounds)[slot] : 0;
}

u32 hitGameMaterial(PhysicsBody& body, u32 entry, u32 triangle) {
    // 0x645210
    const PhysicsShape* s = shapeOf(body, entry);
    if (!s || !s->hasData()) return 0;
    if (s->type() != 5) return s->data().gameMaterialId;  // the shape's own (+0x10)
    const Modifier* m = body.entity().owner;
    if (!m) return 0;

    // 0x645280: the triangle's layer-0 id in the .geo's per-triangle game materials (0 without)
    const std::shared_ptr<const MeshGeometry> g = m->meshGeometry(s->data().geoKey);
    u32 element = 0, local = 0;
    if (!g || !elementOf(*g, triangle, element, local)) return 0;

    return g->materialIds[element][local];
}

std::shared_ptr<const std::vector<u32>> loadSurfaceSounds(const LyN::BigFile::Library& library, u32 matKey) {
    static std::unordered_map<u32, std::shared_ptr<const std::vector<u32>>> cache;
    static std::unordered_map<u32, u32> sounds;
    if (auto it = cache.find(matKey); it != cache.end()) return it->second;
    auto soundOf = [&](u32 mta) -> u32 {
        if (!mta) return 0;
        if (auto it = sounds.find(mta); it != sounds.end()) return it->second;
        u32 id = 0;
        try {
            auto bytes = library.read(mta);
            if (!bytes) throw Gear::LoadError("not in any archive");
            id = LyN::K3D::parseMaterial(LyN::Resource::Resource(std::move(*bytes)))
                     .soundTypeId;  // MAT_SoundTypeIdGet (+0x20)
        } catch (const std::exception& e) {
            Gear::logCoded("MOTION", Gear::Severity::Warning, 9003, "hit material $k%08X (%s): %s", mta,
                           library.nameOf(mta).c_str(), e.what());
        }
        sounds[mta] = id;
        return id;
    };

    std::shared_ptr<std::vector<u32>> list;
    try {
        auto bytes = library.read(matKey);
        if (!bytes) throw Gear::LoadError("not in any archive");
        list = std::make_shared<std::vector<u32>>();
        for (u32 mta : LyN::K3D::parseMaterialList(LyN::Resource::Resource(std::move(*bytes))))
            list->push_back(soundOf(mta));
    } catch (const std::exception& e) {
        Gear::logCoded("MOTION", Gear::Severity::Warning, 9004, "hit material list $k%08X (%s): %s", matKey,
                       library.nameOf(matKey).c_str(), e.what());
        list.reset();
    }

    cache[matKey] = list;
    return list;
}

}  // namespace LyN::Motion
