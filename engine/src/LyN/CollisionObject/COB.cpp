// COB (the collision object): the .coi loader (0x74CF40), the collision mesh built from a .geo (point and element
// tables, the face-normal snap of 0x7BA650, the edge adjacency of 0x52A5D0, the bounding volume), and the COB world
// that the DYN character controller queries by box. Header and format: docs/formats/physics.md, sections 1-3.
// Built with -ffp-contract=off.
#include "CollisionObject/COB.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/Lights.h"  // readModifierHeader
#include "K3D/Scene.h"
#include "SweepAndPrune/BodyBoxes.h"

namespace LyN::CollisionObject {

namespace {

// The .coi's format versions (COB v27 is the shipped one, loader 0x74CF40).
constexpr u32 kTypeMinVersion = 2;           // the u16 type is stored from this version on
constexpr u32 kGml2MinVersion = 3;           // the layer-1 (sound) material list key is stored from this version on
constexpr u32 kNavmeshMinVersion = 4;        // versions 4 to 0x1A carry legacy navmesh data (0x7B1D60)
constexpr u32 kLegacyMaxVersion = 0x1A;      // up to this version the file has legacy pad words (and navmesh data)
constexpr u32 kCrossableMinVersion = 0x1A;   // mu32_Crossable is stored from this version on

// The modifier header's flags (mdf+0xC) as the loader and the object initialisation set them.
constexpr u32 kMdfFlagApplied = 2;     // 2 applied (the loader sets it)
constexpr u32 kMdfFlagLoaderBit8 = 8;  // the other run-time bit the loader sets
constexpr u32 kMdfRuntimeBits = 10;    // 2 | 8: the run-time bits (0x63EBC0 derives them from the authored ones)
constexpr u32 kMdfAuthoredBits = 5;    // 1 | 4: the authored bits they come from, shifted left by one

// The object's mu32_ControlFlags bit that makes a COB inactive (0x602FE0).
constexpr u32 kControlFlagInactive = 0x20000000;

// A face-normal component under this magnitude is snapped to 0 (0x7BA650's first lines).
constexpr f32 kNormalSnapThreshold = 1e-5f;

// The geometry's stored bounding volume kind (the loader's +0x10).
constexpr u32 kBoundsTypeSphere = 0;  // centre + radius
constexpr u32 kBoundsTypeBox = 1;     // centre + half extents

constexpr int kBoxCornerCount = 8;  // a box has eight corners: bit 0 picks x, bit 1 y, bit 2 z (max when set)

// The log codes of the world loader (tag "COB").
constexpr int kLogCodeGameMaterialList = 9001;  // a .gml/.gms did not load
constexpr int kLogCodeCollisionMesh = 9002;     // a .geo did not load as a collision mesh
constexpr int kLogCodeCollisionObject = 9003;   // a .coi (or its object) did not load

}  // namespace

CobFile parseCob(const LyN::Resource::Resource& resource) {
    resource.expectTag("COB");
    const u32 version = resource.version();
    LyN::Resource::Reader reader(resource.data());
    const LyN::K3D::ModifierHeader header = LyN::K3D::readModifierHeader(reader);  // 0x6ECC80
    CobFile cob;

    cob.mdfFlags = header.flags | kMdfFlagApplied | kMdfFlagLoaderBit8;
    if (version >= 1 && version <= kLegacyMaxVersion) reader.skip(4);

    size_t offset = reader.pos();
    cob.geoKey = resource.keyAt(offset, reader.readU32());
    offset = reader.pos();
    cob.gmlKey = resource.keyAt(offset, reader.readU32());
    if (version >= kGml2MinVersion) {
        offset = reader.pos();
        cob.gml2Key = resource.keyAt(offset, reader.readU32());
    }

    if (version >= kTypeMinVersion) {
        cob.type = reader.readU16();
        if (version <= kLegacyMaxVersion) reader.skip(2);
    }

    if (version >= kCrossableMinVersion) cob.crossable = reader.readU32();

    // 4 <= v <= 0x1A: legacy navmesh data (0x7B1D60), read and discarded; no shipped file has it
    if (version >= kNavmeshMinVersion && version <= kLegacyMaxVersion) {
        throw Gear::LoadError(Gear::format("COB version %u with navmesh data not supported", version));
    }

    return cob;
}

u16 Geometry::materialId(int layer, u32 element, u32 triangle) const {
    if (materials.empty() || element >= elements.size() || triangle >= materials[element].size()) return 0;

    // kept: an if chain changes the code (checked)
    return layer == 0 ? materials[element][triangle].first : layer == 1 ? materials[element][triangle].second : 0;
}

const std::vector<std::vector<Geometry::Adjacent>>& Geometry::adjacency() const {
    if (adjacencyBuilt_) return adjacency_;
    adjacencyBuilt_ = true;

    // 0x52A5D0: every point's corners (element, triangle) in element and triangle order, then per
    // triangle edge the last other triangle in the first point's list that also has the second point
    struct Corner {
        u32 element, triangle;
    };

    std::vector<std::vector<Corner>> cornersOfPoint(points.size());
    for (u32 elementIndex = 0; elementIndex < elements.size(); elementIndex++) {
        for (u32 triangleIndex = 0; triangleIndex < elements[elementIndex].triangles.size(); triangleIndex++) {
            for (u16 pointIndex : elements[elementIndex].triangles[triangleIndex]) {
                if (pointIndex < cornersOfPoint.size()) {
                    cornersOfPoint[pointIndex].push_back({elementIndex, triangleIndex});
                }
            }
        }
    }

    adjacency_.resize(elements.size());
    for (u32 elementIndex = 0; elementIndex < elements.size(); elementIndex++) {
        adjacency_[elementIndex].resize(elements[elementIndex].triangles.size());
        for (u32 triangleIndex = 0; triangleIndex < elements[elementIndex].triangles.size(); triangleIndex++) {
            const auto& triangle = elements[elementIndex].triangles[triangleIndex];
            Adjacent& adjacent = adjacency_[elementIndex][triangleIndex];

            for (int edge = 0; edge < 3; edge++) {
                const u16 firstPoint = triangle[edge];
                const u16 secondPoint = triangle[(edge + 1) % 3];
                if (firstPoint >= cornersOfPoint.size()) continue;

                for (const Corner& corner : cornersOfPoint[firstPoint]) {
                    if (corner.element == elementIndex && corner.triangle == triangleIndex) continue;

                    const auto& other = elements[corner.element].triangles[corner.triangle];
                    if (other[0] == secondPoint || other[1] == secondPoint || other[2] == secondPoint) {
                        adjacent.tri[edge] = corner.triangle;
                        adjacent.elem[edge] = u16(corner.element);
                    }
                }
            }
        }
    }

    return adjacency_;
}

const Gear::Vec3& Geometry::normalSnapped(u32 element, u32 triangle) const {
    const Element& meshElement = elements[element];
    Gear::Vec3& normal = const_cast<Gear::Vec3&>(meshElement.normals[triangle]);
    if (!meshElement.snapped[triangle]) {
        if (!(kNormalSnapThreshold <= std::fabs(normal.x))) normal.x = 0;
        if (!(kNormalSnapThreshold <= std::fabs(normal.y))) normal.y = 0;
        if (!(kNormalSnapThreshold <= std::fabs(normal.z))) normal.z = 0;
        meshElement.snapped[triangle] = 1;
    }

    return normal;
}

Geometry buildGeometry(const LyN::K3D::GeometricMesh& mesh) {
    Geometry geometry;
    geometry.points = mesh.points;
    geometry.elements.resize(mesh.elements.size());
    for (size_t elementIndex = 0; elementIndex < mesh.elements.size(); elementIndex++) {
        const LyN::K3D::Element& sourceElement = mesh.elements[elementIndex];
        Geometry::Element& element = geometry.elements[elementIndex];
        element.materialId = sourceElement.materialId;
        element.flags = sourceElement.flags;
        element.triangles.resize(sourceElement.triangles.size());
        for (size_t triangleIndex = 0; triangleIndex < sourceElement.triangles.size(); triangleIndex++) {
            for (int corner = 0; corner < 3; corner++) {
                const u16 pointIndex = sourceElement.triangles[triangleIndex].point[corner];
                if (pointIndex >= geometry.points.size()) {
                    throw Gear::LoadError("collision triangle index out of range");
                }

                element.triangles[triangleIndex][corner] = pointIndex;
            }
        }

        element.normals = sourceElement.faceNormals;  // (unsnapped: normalSnapped does what 0x7BA650 does in place)
        element.snapped.assign(element.normals.size(), 0);
        geometry.firstTriangle.push_back(geometry.triangleCount);
        geometry.triangleCount += u32(element.triangles.size());
    }

    if (geometry.triangleCount == 0) throw Gear::LoadError("collision mesh without triangles");

    geometry.materials = mesh.triangleMaterials;
    geometry.octree = mesh.octree;

    // The bounding volume (the loader's +0x10): the stored box or sphere, else the points' box
    constexpr f32 inf = std::numeric_limits<f32>::infinity();
    geometry.boundsMin = {inf, inf, inf};
    geometry.boundsMax = {-inf, -inf, -inf};
    for (const Gear::Vec3& point : geometry.points) {
        geometry.boundsMin = {std::min(geometry.boundsMin.x, point.x), std::min(geometry.boundsMin.y, point.y),
                              std::min(geometry.boundsMin.z, point.z)};
        geometry.boundsMax = {std::max(geometry.boundsMax.x, point.x), std::max(geometry.boundsMax.y, point.y),
                              std::max(geometry.boundsMax.z, point.z)};
    }

    if (mesh.tailRead && mesh.gpu.boundsType == kBoundsTypeBox) {
        geometry.boundsMin = mesh.gpu.boundsCenter - mesh.gpu.boundsHalf;
        geometry.boundsMax = mesh.gpu.boundsCenter + mesh.gpu.boundsHalf;
    } else if (mesh.tailRead && mesh.gpu.boundsType == kBoundsTypeSphere) {
        const f32 radius = mesh.gpu.boundsRadius;
        geometry.boundsMin = mesh.gpu.boundsCenter - Gear::Vec3{radius, radius, radius};
        geometry.boundsMax = mesh.gpu.boundsCenter + Gear::Vec3{radius, radius, radius};
    }

    return geometry;
}

void transformBox(const LyN::Math::TrMatrix& matrix, Gear::Vec3 lo, Gear::Vec3 hi, Gear::Vec3& outLo,
                  Gear::Vec3& outHi) {
    constexpr f32 inf = std::numeric_limits<f32>::infinity();
    outLo = {inf, inf, inf};
    outHi = {-inf, -inf, -inf};
    for (int corner = 0; corner < kBoxCornerCount; corner++) {
        const Gear::Vec3 point{corner & 1 ? hi.x : lo.x, corner & 2 ? hi.y : lo.y, corner & 4 ? hi.z : lo.z};
        const Gear::Vec3 world = LyN::Math::mulPoint(matrix, point);
        outLo = {std::min(outLo.x, world.x), std::min(outLo.y, world.y), std::min(outLo.z, world.z)};
        outHi = {std::max(outHi.x, world.x), std::max(outHi.y, world.y), std::max(outHi.z, world.z)};
    }
}

World::~World() {
    if (!snp) return;

    for (Instance& instance : instances) snp->bodyDestroy(instance);
}

void World::query(Gear::Vec3 lo, Gear::Vec3 hi, std::vector<const Instance*>& out) const {
    for (const Instance& instance : instances) {
        if (instance.boxMax.x < lo.x || instance.boxMin.x > hi.x || instance.boxMax.y < lo.y ||
            instance.boxMin.y > hi.y || instance.boxMax.z < lo.z || instance.boxMin.z > hi.z) {
            continue;
        }

        out.push_back(&instance);
    }
}

size_t World::triangleCount() const {
    size_t count = 0;
    for (const Instance& instance : instances) count += instance.geometry ? instance.geometry->triangleCount : 0;

    return count;
}

namespace {

// default.cfg's SNP_SizeColmapZDM: the references the exe's one sweep-and-prune manager holds (docs/formats/physics.md
// 6, `0xB7F270` reads it for manager 0; 0x400 only when the variable is missing)
constexpr u32 kSnpReferences = 3600;

}  // namespace

Gear::Vec3 Instance::position() const {
    // 0xB7FCC0 links the object's transform: its position now, from the object itself when a modifier runs it
    if (objectMatrix) return {objectMatrix->at(0, 3), objectMatrix->at(1, 3), objectMatrix->at(2, 3)};
    return matrix.t;
}

Gear::Vec3 Instance::oldPosition() const {
    // 0xB7FC80 links 0x633B20's transform: the old one when the object keeps one (no COB's does, control flag 0x100
    // is not set: its current one)
    return objectMatrix ? position() : oldMatrix.t;
}

void Instance::boxUpdate() {
    // 0x6B3CB0: the mesh's bounds through the object's transform (the axes only: the reference adds the position),
    // handed to the reference and queued
    if (!geometry || !manager) return;

    const LyN::Math::TrMatrix current = objectMatrix ? LyN::Math::TrMatrix::fromMat4(*objectMatrix) : matrix;
    const LyN::SweepAndPrune::BoxWords box =
        LyN::SweepAndPrune::boxTurned(geometry->boundsMin, geometry->boundsMax, current);
    manager->boxSet(*this, box.data());
}

World buildWorld(const LyN::BigFile::Library& library, const std::vector<LyN::K3D::SceneCollisionObject>& objects) {
    World world;
    std::unordered_map<u32, std::shared_ptr<const Geometry>> geometries;
    std::unordered_map<u32, std::shared_ptr<const GameMaterialList>> lists;

    auto list = [&](u32 key) -> std::shared_ptr<const GameMaterialList> {
        if (!key) return nullptr;
        if (auto found = lists.find(key); found != lists.end()) return found->second;

        std::shared_ptr<const GameMaterialList> materialList;
        try {
            auto bytes = library.read(key);
            if (!bytes) throw Gear::LoadError("not in any archive");
            materialList =
                std::make_shared<GameMaterialList>(parseGameMaterialList(LyN::Resource::Resource(std::move(*bytes))));
        } catch (const std::exception& error) {
            Gear::logCoded("COB", Gear::Severity::Warning, kLogCodeGameMaterialList, "game materials $k%08X (%s): %s",
                           key, library.nameOf(key).c_str(), error.what());
        }

        lists[key] = materialList;
        return materialList;
    };

    for (const LyN::K3D::SceneCollisionObject& object : objects) {
        try {
            auto bytes = library.read(object.coiKey);
            if (!bytes) throw Gear::LoadError("not in any archive");

            Instance instance;
            instance.objectKey = object.objectKey;
            instance.coiKey = object.coiKey;
            instance.name = library.nameOf(object.objectKey);
            instance.cob = parseCob(LyN::Resource::Resource(std::move(*bytes)));

            // 0x6B9D60 -> 0x63EBC0: the loader sets runtime bits 2/8,
            // then initialization derives them from the authored bits 1/4.
            // Static COBs use these instances without a live Modifier.
            instance.cob.mdfFlags =
                (instance.cob.mdfFlags & ~kMdfRuntimeBits) | ((instance.cob.mdfFlags & kMdfAuthoredBits) << 1);
            instance.matrix = object.transform;
            instance.oldMatrix = object.transform;
            instance.controlFlags = object.controlFlags;
            instance.sectors = object.sectors;

            // 0x602FE0's flags: the run-time applied bit 0x400 (the initialisation's, from the
            // file's 0x4 and the fathers', not the file's 0x400) without 0x20000000
            instance.applies = object.applied;
            instance.active = object.applied && !(object.controlFlags & kControlFlagInactive);
            if (!instance.cob.geoKey) throw Gear::LoadError("no collision mesh");

            auto cached = geometries.find(instance.cob.geoKey);
            if (cached == geometries.end()) {
                std::shared_ptr<const Geometry> geometry;
                try {
                    auto geometryBytes = library.read(instance.cob.geoKey);
                    if (!geometryBytes) throw Gear::LoadError("not in any archive");

                    const LyN::K3D::Visual visual =
                        LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*geometryBytes)));
                    if (visual.type != LyN::K3D::VisualType::Mesh) throw Gear::LoadError("not a mesh");

                    geometry = std::make_shared<Geometry>(buildGeometry(visual.mesh));
                } catch (const std::exception& error) {
                    Gear::logCoded("COB", Gear::Severity::Warning, kLogCodeCollisionMesh,
                                   "collision mesh $k%08X (%s): %s", instance.cob.geoKey,
                                   library.nameOf(instance.cob.geoKey).c_str(), error.what());
                }

                cached = geometries.emplace(instance.cob.geoKey, geometry).first;
            }

            instance.geometry = cached->second;
            if (!instance.geometry) continue;

            instance.gml = list(instance.cob.gmlKey);
            instance.gml2 = list(instance.cob.gml2Key);
            transformBox(instance.matrix, instance.geometry->boundsMin, instance.geometry->boundsMax, instance.boxMin,
                         instance.boxMax);
            world.instances.push_back(std::move(instance));
        } catch (const std::exception& error) {
            Gear::logCoded("COB", Gear::Severity::Warning, kLogCodeCollisionObject,
                           "collision object $k%08X (%s) of $k%08X (%s): %s", object.coiKey,
                           library.nameOf(object.coiKey).c_str(), object.objectKey,
                           library.nameOf(object.objectKey).c_str(), error.what());
        }
    }

    // The sweep-and-prune references, in the order of the objects: each COB modifier makes its reference when it is
    // made (0x6B9FF0), then every object's initialisation takes the box (0x6B9D60 -> 0x6B3CB0) and the object's apply
    // suspends the reference of a COB that doesn't apply (0x6B9830 with 0).
    // [I] The exe makes the modifiers as the world loads its objects and runs the initialisations after; the order here
    // is the scene's object order and the references of the level are made at once (docs/deviations.md).
    world.snp = std::make_shared<LyN::SweepAndPrune::Manager>(kSnpReferences);
    for (Instance& instance : world.instances) world.snp->bodyCreate(instance);
    for (Instance& instance : world.instances) {
        instance.boxUpdate();
        if (!instance.applies || !(instance.cob.mdfFlags & kMdfFlagApplied)) world.snp->bodyApply(instance, false);
    }

    return world;
}

}  // namespace LyN::CollisionObject
