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

// HitSurface (source): what a query hit reads from the body and shape it hit, the loaders of the files behind it and
// the collision groups' tables.
//   hitSurface, hitGameMaterial   0x645540, 0x645210 (0x645280, 0x6456A0, 0x6457C0 for a mesh)
//   loadSurfaceSounds             a .mat's materials' sound ids, once per key (log codes 9003, 9004)
//   GameMaterials, loadGameMaterials   a .gml and the library material of each game material (0x737480; 9002)
//   loadMeshGeometry, loadMeshData     a .geo's points, triangles and material ids (0x4CC020, 0x511E00; 9001)
//   groupQueryFlags, queryFlags, groupRules, collisionRules   0x647340, 0x7A82A0, 0x6460A0, 0x7A7BE0
//
// Was: hit_surface.cpp (hitSurface, hitGameMaterial, loadSurfaceSounds), game_materials.cpp (GameMaterials),
// geometry.cpp (MeshGeometry), collision_group.cpp (the groups' rules and query flags).
// Specified in docs/formats/motion.md 3 and 3.1.

namespace LyN::Motion {

namespace {

// The engine's shape type of a triangle mesh (PhysicsShape::type(): 1 sphere, 2 box, 3 capsule, 4 hull, 5 mesh)
constexpr u32 kEngineShapeMesh = 5;

// The original triangle index of a hit that has none (0x6456A0 answers "not found")
constexpr u32 kNoTriangle = 0xFFFFFFFFu;

// A .mat slot is the element's u16 (0x6457C0)
constexpr u32 kSlotMask = 0xFFFF;

// The MOTION log codes of the loaders (Gear::logCoded, tag "MOTION"): the mesh, the game materials, a hit material
// and a hit material list that can't be read
constexpr int kLogMeshUnreadable = 9001;
constexpr int kLogGameMaterialsUnreadable = 9002;
constexpr int kLogHitMaterialUnreadable = 9003;
constexpr int kLogHitMaterialListUnreadable = 9004;

// The collision groups: the tables hold groups 0..19 (groups past 19: none)
constexpr u32 kGroupCount = 20;

// Shape::flags (docs/formats/motion.md 1c): 0x8 the rules come from the group table, 0x10 the query flags do
constexpr u32 kShapeFlagGroupRules = 0x8;
constexpr u32 kShapeFlagGroupQueryFlags = 0x10;

// The query-flag bits a shape keeps from its file (0x645320 answers for 0x4, 0x8, 0x10, 0x20, 0x40, 0x80)
constexpr u64 kFileQueryBits = 0xFC;

const PhysicsShape* shapeOf(PhysicsBody& body, u32 entry) {
    for (const auto& shape : body.shapes())
        if (shape->entry() == entry) return shape.get();
    return nullptr;
}

// 0x6456A0: the element `triangle` is in and its index there, from the elements' triangle counts
bool elementOf(const MeshGeometry& geometry, u32 triangle, u32& element, u32& local) {
    if (triangle == kNoTriangle) return false;
    u32 firstTriangle = 0;
    for (u32 i = 0; i < geometry.materialIds.size(); i++) {
        const u32 triangleCount = u32(geometry.materialIds[i].size());
        if (triangle < firstTriangle + triangleCount) {
            element = i;
            local = triangle - firstTriangle;
            return true;
        }

        firstTriangle += triangleCount;
    }

    return false;
}

}  // namespace

u32 hitSurface(PhysicsBody& body, u32 entry, u32 triangle) {
    // 0x645540
    const PhysicsShape* shape = shapeOf(body, entry);
    if (!shape || !shape->hasData()) return 0;
    if (shape->type() != kEngineShapeMesh) return shape->data().soundMaterialId;  // the shape's own (+0x14)
    const Modifier* modifier = body.entity().owner;
    if (!modifier) return 0;

    // The mesh's .geo (the shape's +0x90) and the .mat's sound ids
    const std::shared_ptr<const MeshGeometry> geometry = modifier->meshGeometry(shape->data().geoKey);
    const std::shared_ptr<const std::vector<u32>> sounds = modifier->surfaceSounds();  // the modifier's +0x48
    if (!geometry || !sounds) return 0;

    // 0x6457C0: the element's material slot (0 when the triangle isn't found)
    u32 slot = 0;
    u32 element = 0;
    u32 local = 0;

    if (elementOf(*geometry, triangle, element, local)) slot = geometry->elementMaterials[element];
    slot &= kSlotMask;

    return slot < sounds->size() ? (*sounds)[slot] : 0;
}

u32 hitGameMaterial(PhysicsBody& body, u32 entry, u32 triangle) {
    // 0x645210
    const PhysicsShape* shape = shapeOf(body, entry);
    if (!shape || !shape->hasData()) return 0;
    if (shape->type() != kEngineShapeMesh) return shape->data().gameMaterialId;  // the shape's own (+0x10)
    const Modifier* modifier = body.entity().owner;
    if (!modifier) return 0;

    // 0x645280: the triangle's layer-0 id in the .geo's per-triangle game materials (0 without)
    const std::shared_ptr<const MeshGeometry> geometry = modifier->meshGeometry(shape->data().geoKey);
    u32 element = 0;
    u32 local = 0;

    if (!geometry || !elementOf(*geometry, triangle, element, local)) return 0;

    return geometry->materialIds[element][local];
}

std::shared_ptr<const std::vector<u32>> loadSurfaceSounds(const LyN::BigFile::Library& library, u32 matKey) {
    static std::unordered_map<u32, std::shared_ptr<const std::vector<u32>>> cache;
    static std::unordered_map<u32, u32> soundByMaterial;
    if (auto it = cache.find(matKey); it != cache.end()) return it->second;
    auto soundOf = [&](u32 materialKey) -> u32 {
        if (!materialKey) return 0;
        if (auto it = soundByMaterial.find(materialKey); it != soundByMaterial.end()) return it->second;
        u32 id = 0;
        try {
            auto bytes = library.read(materialKey);
            if (!bytes) throw Gear::LoadError("not in any archive");
            id = LyN::K3D::parseMaterial(LyN::Resource::Resource(std::move(*bytes)))
                     .soundTypeId;  // MAT_SoundTypeIdGet (+0x20)
        } catch (const std::exception& error) {
            Gear::logCoded("MOTION", Gear::Severity::Warning, kLogHitMaterialUnreadable, "hit material $k%08X (%s): %s",
                           materialKey, library.nameOf(materialKey).c_str(), error.what());
        }
        soundByMaterial[materialKey] = id;
        return id;
    };

    std::shared_ptr<std::vector<u32>> soundIds;
    try {
        auto bytes = library.read(matKey);
        if (!bytes) throw Gear::LoadError("not in any archive");
        soundIds = std::make_shared<std::vector<u32>>();
        for (u32 materialKey : LyN::K3D::parseMaterialList(LyN::Resource::Resource(std::move(*bytes))))
            soundIds->push_back(soundOf(materialKey));
    } catch (const std::exception& error) {
        Gear::logCoded("MOTION", Gear::Severity::Warning, kLogHitMaterialListUnreadable,
                       "hit material list $k%08X (%s): %s", matKey, library.nameOf(matKey).c_str(), error.what());
        soundIds.reset();
    }

    cache[matKey] = soundIds;
    return soundIds;
}

const LyN::MotionLibrary::Material* GameMaterials::find(u32 id) const {
    const LyN::CollisionObject::GameMaterial& gameMaterial = LyN::CollisionObject::findMaterial(&list, id);
    if (list.materials.empty() || &gameMaterial < list.materials.data() ||
        &gameMaterial >= list.materials.data() + list.materials.size())
        return nullptr;

    return &physics[size_t(&gameMaterial - list.materials.data())];
}

std::shared_ptr<const GameMaterials> loadGameMaterials(const LyN::BigFile::Library& library, u32 gmlKey) {
    static std::unordered_map<u32, std::shared_ptr<const GameMaterials>> cache;
    if (auto it = cache.find(gmlKey); it != cache.end()) return it->second;
    std::shared_ptr<GameMaterials> materials;
    try {
        auto bytes = library.read(gmlKey);
        if (!bytes) throw Gear::LoadError("not in any archive");
        materials = std::make_shared<GameMaterials>();
        materials->list = LyN::CollisionObject::parseGameMaterialList(LyN::Resource::Resource(std::move(*bytes)));
        for (const LyN::CollisionObject::GameMaterial& gameMaterial : materials->list.materials) {
            LyN::MotionLibrary::Material libraryMaterial;
            libraryMaterial.name = gameMaterial.name;
            libraryMaterial.friction = gameMaterial.friction;
            libraryMaterial.queriesFlags = gameMaterial.queriesFlags;
            libraryMaterial.restitution = gameMaterial.restitution;
            materials->physics.push_back(libraryMaterial);
        }
    } catch (const std::exception& error) {
        Gear::logCoded("MOTION", Gear::Severity::Warning, kLogGameMaterialsUnreadable, "game materials $k%08X (%s): %s",
                       gmlKey, library.nameOf(gmlKey).c_str(), error.what());
        materials.reset();
    }

    cache[gmlKey] = materials;
    return materials;
}

std::shared_ptr<const MeshGeometry> loadMeshGeometry(const LyN::BigFile::Library& library, u32 geoKey) {
    static std::unordered_map<u32, std::shared_ptr<const MeshGeometry>> cache;
    if (auto it = cache.find(geoKey); it != cache.end()) return it->second;
    std::shared_ptr<MeshGeometry> geometry;
    try {
        auto bytes = library.read(geoKey);
        if (!bytes) throw Gear::LoadError("not in any archive");
        const LyN::K3D::Visual visual = LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*bytes)));
        if (visual.type != LyN::K3D::VisualType::Mesh) throw Gear::LoadError("not a mesh");
        geometry = std::make_shared<MeshGeometry>();
        std::vector<u16> indices;
        for (size_t e = 0; e < visual.mesh.elements.size(); e++) {
            const LyN::K3D::Element& element = visual.mesh.elements[e];
            std::vector<u16> materialIds;
            for (size_t t = 0; t < element.triangles.size(); t++) {
                for (u16 pointIndex : element.triangles[t].point) {
                    if (pointIndex >= visual.mesh.points.size()) throw Gear::LoadError("triangle index out of range");
                    indices.push_back(pointIndex);
                }

                // 0x511E00(0, element, triangle): 0 without the data or out of its range
                const auto& triangleMaterials = visual.mesh.triangleMaterials;
                materialIds.push_back(e < triangleMaterials.size() && t < triangleMaterials[e].size()
                                          ? triangleMaterials[e][t].first
                                          : 0);
            }

            geometry->materialIds.push_back(std::move(materialIds));
            geometry->elementMaterials.push_back(element.materialId);
        }

        geometry->data = std::make_shared<const LyN::MotionLibrary::MeshData>(visual.mesh.points, indices);
    } catch (const std::exception& error) {
        Gear::logCoded("MOTION", Gear::Severity::Warning, kLogMeshUnreadable, "mesh $k%08X (%s): %s", geoKey,
                       library.nameOf(geoKey).c_str(), error.what());
        geometry.reset();
    }

    cache[geoKey] = geometry;
    return geometry;
}

std::shared_ptr<const LyN::MotionLibrary::MeshData> loadMeshData(const LyN::BigFile::Library& library, u32 geoKey) {
    std::shared_ptr<const MeshGeometry> geometry = loadMeshGeometry(library, geoKey);
    return geometry ? geometry->data : nullptr;
}

u64 groupQueryFlags(u32 group) {
    // 0x647340 (group 14: 0; groups past 19: none), the query flags of groups 0..19 in order
    static constexpr u64 kTable[kGroupCount] = {0xAA, 0x1854,  0x40A8,  0x20A4, 0x200A8,  0x200A8, 0x10064,
                                                0x55, 0x100,   0x200,   0x400,  0x57,     0x10A8,  0x854,
                                                0,    0x40058, 0x800A8, 0x8000, 0x1000A8, 0x2000A8};

    return group < kGroupCount ? kTable[group] : 0;
}

u64 groupRules(u32 group) {
    // 0x6460A0 (the table's cells as each group's rules), the rules of groups 0..19 in order
    static constexpr u64 kRules[kGroupCount] = {0x1012,  0xD9813, 0x40000, 0x40000, 0xD9803, 0x40000, 0,
                                                0x40000, 0x100,   0x200,   0x400,   0x41012, 0xD9813, 0,
                                                0,       0x41012, 0x1012,  0,       0x498BE, 0x1012};

    return group < kGroupCount ? kRules[group] : 0;
}

u64 collisionRules(const Shape& shape) {
    return (shape.flags & kShapeFlagGroupRules) ? groupRules(shape.collisionGroup) : shape.collisionRules;
}

u64 queryFlags(const Shape& shape) {
    // 0x7A82A0 -> 0x647F00(flags, group, 0): the bits 0x645320 answers for (0x4, 0x8, 0x10, 0x20,
    // 0x40, 0x80) from the file, the others from the group's
    if (!(shape.flags & kShapeFlagGroupQueryFlags)) return shape.queryFlags;

    return (shape.queryFlags & kFileQueryBits) | (groupQueryFlags(shape.collisionGroup) & ~kFileQueryBits);
}

}  // namespace LyN::Motion
