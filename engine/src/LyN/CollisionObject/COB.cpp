#include "CollisionObject/COB.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

#include "BigFile/Archive.h"
#include "Gear/Logging/Log.h"
#include "K3D/light.h"  // readModifierHeader
#include "K3D/Scene.h"

namespace LyN::CollisionObject {

CobFile parseCob(const LyN::Resource::Resource& resource) {
    resource.expectTag("COB");
    const u32 v = resource.version();
    LyN::Resource::Reader r(resource.data());
    const LyN::K3D::ModifierHeader header = LyN::K3D::readModifierHeader(r);  // 0x6ECC80
    CobFile c;

    c.mdfFlags = header.flags | 2 | 8;
    if (v >= 1 && v <= 0x1A) r.skip(4);
    size_t at = r.pos();
    c.geoKey = resource.keyAt(at, r.readU32());
    at = r.pos();
    c.gmlKey = resource.keyAt(at, r.readU32());
    if (v >= 3) {
        at = r.pos();
        c.gml2Key = resource.keyAt(at, r.readU32());
    }

    if (v >= 2) {
        c.type = r.readU16();
        if (v <= 0x1A) r.skip(2);
    }

    if (v >= 0x1A) c.crossable = r.readU32();

    // 4 <= v <= 0x1A: legacy navmesh data (0x7B1D60), read and discarded; no shipped file has it
    if (v >= 4 && v <= 0x1A) throw Gear::LoadError(Gear::format("COB version %u with navmesh data not supported", v));
    return c;
}

u16 Geometry::materialId(int layer, u32 element, u32 triangle) const {
    if (materials.empty() || element >= elements.size() || triangle >= materials[element].size()) return 0;
    return layer == 0 ? materials[element][triangle].first : layer == 1 ? materials[element][triangle].second : 0;
}

const std::vector<std::vector<Geometry::Adjacent>>& Geometry::adjacency() const {
    if (adjacencyBuilt_) return adjacency_;
    adjacencyBuilt_ = true;

    // 0x52A5D0: every point's corners (element, triangle) in element and triangle order, then per
    // triangle edge the last other triangle in the first point's list that also has the second point
    struct Corner {
        u32 elem, tri;
    };

    std::vector<std::vector<Corner>> corners(points.size());
    for (u32 e = 0; e < elements.size(); e++)
        for (u32 t = 0; t < elements[e].triangles.size(); t++)
            for (u16 p : elements[e].triangles[t])
                if (p < corners.size()) corners[p].push_back({e, t});
    adjacency_.resize(elements.size());
    for (u32 e = 0; e < elements.size(); e++) {
        adjacency_[e].resize(elements[e].triangles.size());
        for (u32 t = 0; t < elements[e].triangles.size(); t++) {
            const auto& tri = elements[e].triangles[t];
            Adjacent& adj = adjacency_[e][t];
            for (int k = 0; k < 3; k++) {
                const u16 a = tri[k], b = tri[(k + 1) % 3];
                if (a >= corners.size()) continue;
                for (const Corner& c : corners[a]) {
                    if (c.elem == e && c.tri == t) continue;
                    const auto& other = elements[c.elem].triangles[c.tri];
                    if (other[0] == b || other[1] == b || other[2] == b) {
                        adj.tri[k] = c.tri;
                        adj.elem[k] = u16(c.elem);
                    }
                }
            }
        }
    }

    return adjacency_;
}

const Gear::Vec3& Geometry::normalSnapped(u32 element, u32 triangle) const {
    const Element& e = elements[element];
    Gear::Vec3& n = const_cast<Gear::Vec3&>(e.normals[triangle]);
    if (!e.snapped[triangle]) {
        if (!(1e-5f <= std::fabs(n.x))) n.x = 0;
        if (!(1e-5f <= std::fabs(n.y))) n.y = 0;
        if (!(1e-5f <= std::fabs(n.z))) n.z = 0;
        e.snapped[triangle] = 1;
    }

    return n;
}

Geometry buildGeometry(const LyN::K3D::GeometricMesh& mesh) {
    Geometry g;
    g.points = mesh.points;
    g.elements.resize(mesh.elements.size());
    for (size_t i = 0; i < mesh.elements.size(); i++) {
        const LyN::K3D::Element& src = mesh.elements[i];
        Geometry::Element& e = g.elements[i];
        e.materialId = src.materialId;
        e.flags = src.flags;
        e.triangles.resize(src.triangles.size());
        for (size_t t = 0; t < src.triangles.size(); t++) {
            for (int k = 0; k < 3; k++) {
                const u16 p = src.triangles[t].point[k];
                if (p >= g.points.size()) throw Gear::LoadError("collision triangle index out of range");
                e.triangles[t][k] = p;
            }
        }

        e.normals = src.faceNormals;  // (unsnapped: normalSnapped does what 0x7BA650 does in place)
        e.snapped.assign(e.normals.size(), 0);
        g.firstTriangle.push_back(g.triangleCount);
        g.triangleCount += u32(e.triangles.size());
    }

    if (g.triangleCount == 0) throw Gear::LoadError("collision mesh without triangles");
    g.materials = mesh.triangleMaterials;
    g.octree = mesh.octree;

    // The bounding volume (the loader's +0x10): the stored box or sphere, else the points' box
    constexpr f32 inf = std::numeric_limits<f32>::infinity();
    g.boundsMin = {inf, inf, inf};
    g.boundsMax = {-inf, -inf, -inf};
    for (const Gear::Vec3& p : g.points) {
        g.boundsMin = {std::min(g.boundsMin.x, p.x), std::min(g.boundsMin.y, p.y), std::min(g.boundsMin.z, p.z)};
        g.boundsMax = {std::max(g.boundsMax.x, p.x), std::max(g.boundsMax.y, p.y), std::max(g.boundsMax.z, p.z)};
    }

    if (mesh.tailRead && mesh.gpu.boundsType == 1) {
        g.boundsMin = mesh.gpu.boundsCenter - mesh.gpu.boundsHalf;
        g.boundsMax = mesh.gpu.boundsCenter + mesh.gpu.boundsHalf;
    } else if (mesh.tailRead && mesh.gpu.boundsType == 0) {
        const f32 r = mesh.gpu.boundsRadius;
        g.boundsMin = mesh.gpu.boundsCenter - Gear::Vec3{r, r, r};
        g.boundsMax = mesh.gpu.boundsCenter + Gear::Vec3{r, r, r};
    }

    return g;
}

void transformBox(const LyN::Math::TrMatrix& m, Gear::Vec3 lo, Gear::Vec3 hi, Gear::Vec3& outLo, Gear::Vec3& outHi) {
    constexpr f32 inf = std::numeric_limits<f32>::infinity();
    outLo = {inf, inf, inf};
    outHi = {-inf, -inf, -inf};
    for (int c = 0; c < 8; c++) {
        const Gear::Vec3 p{c & 1 ? hi.x : lo.x, c & 2 ? hi.y : lo.y, c & 4 ? hi.z : lo.z};
        const Gear::Vec3 w = LyN::Math::mulPoint(m, p);
        outLo = {std::min(outLo.x, w.x), std::min(outLo.y, w.y), std::min(outLo.z, w.z)};
        outHi = {std::max(outHi.x, w.x), std::max(outHi.y, w.y), std::max(outHi.z, w.z)};
    }
}

void World::query(Gear::Vec3 lo, Gear::Vec3 hi, std::vector<const Instance*>& out) const {
    for (const Instance& i : instances) {
        if (i.boxMax.x < lo.x || i.boxMin.x > hi.x || i.boxMax.y < lo.y || i.boxMin.y > hi.y || i.boxMax.z < lo.z ||
            i.boxMin.z > hi.z)
            continue;
        out.push_back(&i);
    }
}

size_t World::triangleCount() const {
    size_t n = 0;
    for (const Instance& i : instances) n += i.geometry ? i.geometry->triangleCount : 0;
    return n;
}

World buildWorld(const LyN::BigFile::Library& lib, const std::vector<LyN::K3D::SceneCollisionObject>& objects) {
    World world;
    std::unordered_map<u32, std::shared_ptr<const Geometry>> geometries;
    std::unordered_map<u32, std::shared_ptr<const GameMaterialList>> lists;

    auto list = [&](u32 key) -> std::shared_ptr<const GameMaterialList> {
        if (!key) return nullptr;
        if (auto it = lists.find(key); it != lists.end()) return it->second;
        std::shared_ptr<const GameMaterialList> l;
        try {
            auto bytes = lib.read(key);
            if (!bytes) throw Gear::LoadError("not in any archive");
            l = std::make_shared<GameMaterialList>(parseGameMaterialList(LyN::Resource::Resource(std::move(*bytes))));
        } catch (const std::exception& e) {
            Gear::logCoded("COB", Gear::Severity::Warning, 9001, "game materials $k%08X (%s): %s", key,
                           lib.nameOf(key).c_str(), e.what());
        }
        lists[key] = l;
        return l;
    };
    for (const LyN::K3D::SceneCollisionObject& o : objects) {
        try {
            auto bytes = lib.read(o.coiKey);
            if (!bytes) throw Gear::LoadError("not in any archive");
            Instance inst;
            inst.objectKey = o.objectKey;
            inst.coiKey = o.coiKey;
            inst.name = lib.nameOf(o.objectKey);
            inst.cob = parseCob(LyN::Resource::Resource(std::move(*bytes)));

            // 0x6B9D60 -> 0x63EBC0: the loader sets runtime bits 2/8,
            // then initialization derives them from the authored bits 1/4.
            // Static COBs use these instances without a live Modifier.
            inst.cob.mdfFlags = (inst.cob.mdfFlags & ~10u) | ((inst.cob.mdfFlags & 5u) << 1);
            inst.matrix = o.transform;
            inst.oldMatrix = o.transform;
            inst.controlFlags = o.controlFlags;
            inst.sectors = o.sectors;

            // 0x602FE0's flags: the run-time applied bit 0x400 (the initialisation's, from the
            // file's 0x4 and the fathers', not the file's 0x400) without 0x20000000
            inst.active = o.applied && !(o.controlFlags & 0x20000000);
            if (!inst.cob.geoKey) throw Gear::LoadError("no collision mesh");
            auto it = geometries.find(inst.cob.geoKey);
            if (it == geometries.end()) {
                std::shared_ptr<const Geometry> g;
                try {
                    auto geo = lib.read(inst.cob.geoKey);
                    if (!geo) throw Gear::LoadError("not in any archive");
                    const LyN::K3D::Visual visual = LyN::K3D::parseVisual(LyN::Resource::Resource(std::move(*geo)));
                    if (visual.type != LyN::K3D::VisualType::Mesh) throw Gear::LoadError("not a mesh");
                    g = std::make_shared<Geometry>(buildGeometry(visual.mesh));
                } catch (const std::exception& e) {
                    Gear::logCoded("COB", Gear::Severity::Warning, 9002, "collision mesh $k%08X (%s): %s",
                                   inst.cob.geoKey, lib.nameOf(inst.cob.geoKey).c_str(), e.what());
                }

                it = geometries.emplace(inst.cob.geoKey, g).first;
            }

            inst.geometry = it->second;
            if (!inst.geometry) continue;
            inst.gml = list(inst.cob.gmlKey);
            inst.gml2 = list(inst.cob.gml2Key);
            transformBox(inst.matrix, inst.geometry->boundsMin, inst.geometry->boundsMax, inst.boxMin, inst.boxMax);
            world.instances.push_back(std::move(inst));
        } catch (const std::exception& e) {
            Gear::logCoded("COB", Gear::Severity::Warning, 9003, "collision object $k%08X (%s) of $k%08X (%s): %s",
                           o.coiKey, lib.nameOf(o.coiKey).c_str(), o.objectKey, lib.nameOf(o.objectKey).c_str(),
                           e.what());
        }
    }

    return world;
}

}  // namespace LyN::CollisionObject
