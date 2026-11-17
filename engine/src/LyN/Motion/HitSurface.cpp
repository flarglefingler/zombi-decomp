#include "Motion/HitSurface.h"

#include <unordered_map>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/Material.h"
#include "Motion/MotionSetup/File.h"
#include "Motion/MotionSetup/MotionSetupModifier.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Resource/ResourceContainer.h"
#include "K3D/Visual/visual.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"

// HitSurface (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   hit_surface.cpp                   (no class of its own)
//   game_materials.cpp             (no class of its own)
//   geometry.cpp                       (no class of its own)
//   collision_group.cpp           (no class of its own)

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

std::shared_ptr<const MeshGeometry> loadMeshGeometry(const LyN::BigFile::Library& library, u32 geoKey) {
    static std::unordered_map<u32, std::shared_ptr<const MeshGeometry>> cache;
    if (auto it = cache.find(geoKey); it != cache.end()) return it->second;
    std::shared_ptr<MeshGeometry> out;
    try {
        auto bytes = library.read(geoKey);
        if (!bytes) throw Gear::LoadError("not in any archive");
        const LyN::K3D::Visual visual = LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*bytes)));
        if (visual.type != LyN::K3D::VisualType::Mesh) throw Gear::LoadError("not a mesh");
        out = std::make_shared<MeshGeometry>();
        std::vector<u16> indices;
        for (size_t e = 0; e < visual.mesh.elements.size(); e++) {
            const LyN::K3D::Element& element = visual.mesh.elements[e];
            std::vector<u16> ids;
            for (size_t t = 0; t < element.triangles.size(); t++) {
                for (u16 p : element.triangles[t].point) {
                    if (p >= visual.mesh.points.size()) throw Gear::LoadError("triangle index out of range");
                    indices.push_back(p);
                }

                // 0x511E00(0, element, triangle): 0 without the data or out of its range
                const auto& m = visual.mesh.triangleMaterials;
                ids.push_back(e < m.size() && t < m[e].size() ? m[e][t].first : 0);
            }

            out->materialIds.push_back(std::move(ids));
            out->elementMaterials.push_back(element.materialId);
        }

        out->data = std::make_shared<const LyN::MotionLibrary::MeshData>(visual.mesh.points, indices);
    } catch (const std::exception& e) {
        Gear::logCoded("MOTION", Gear::Severity::Warning, 9001, "mesh $k%08X (%s): %s", geoKey,
                       library.nameOf(geoKey).c_str(), e.what());
        out.reset();
    }

    cache[geoKey] = out;
    return out;
}

std::shared_ptr<const LyN::MotionLibrary::MeshData> loadMeshData(const LyN::BigFile::Library& library, u32 geoKey) {
    std::shared_ptr<const MeshGeometry> g = loadMeshGeometry(library, geoKey);
    return g ? g->data : nullptr;
}

u64 groupQueryFlags(u32 group) {
    // 0x647340 (group 14: 0; groups past 19: none)
    static constexpr u64 kTable[20] = {0xAA, 0x1854,  0x40A8,  0x20A4, 0x200A8,  0x200A8, 0x10064,
                                       0x55, 0x100,   0x200,   0x400,  0x57,     0x10A8,  0x854,
                                       0,    0x40058, 0x800A8, 0x8000, 0x1000A8, 0x2000A8};

    return group < 20 ? kTable[group] : 0;
}

u64 groupRules(u32 group) {
    // 0x6460A0 (the table's cells as each group's rules)
    static constexpr u64 kRules[20] = {0x1012,  0xD9813, 0x40000, 0x40000, 0xD9803, 0x40000, 0,
                                       0x40000, 0x100,   0x200,   0x400,   0x41012, 0xD9813, 0,
                                       0,       0x41012, 0x1012,  0,       0x498BE, 0x1012};

    return group < 20 ? kRules[group] : 0;
}

u64 collisionRules(const Shape& s) { return (s.flags & 0x8) ? groupRules(s.collisionGroup) : s.collisionRules; }

u64 queryFlags(const Shape& s) {
    // 0x7A82A0 -> 0x647F00(flags, group, 0): the bits 0x645320 answers for (0x4, 0x8, 0x10, 0x20,
    // 0x40, 0x80) from the file, the others from the group's
    if (!(s.flags & 0x10)) return s.queryFlags;
    constexpr u64 kFileBits = 0xFC;

    return (s.queryFlags & kFileBits) | (groupQueryFlags(s.collisionGroup) & ~kFileBits);
}

}  // namespace LyN::Motion
