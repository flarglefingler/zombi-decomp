#include "motion/world.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

#include "big/archive.h"
#include "core/log.h"
#include "k3d/material.h"
#include "k3d/scene.h"
#include "k3d/visual/visual.h"
#include "motion/collision_group.h"
#include "motion/mtn/file.h"

namespace motion {

namespace {

// Möller–Trumbore, the front face only, as the library's rays (0x888910: the normal
// (P1 − P0) × (P2 − P1) from the index order, dot(n, d) <= 0; docs/formats/motion_library.md 9.3):
// det = −dot(n, d) > 0. The fraction along the segment, or −1. [I] The library's barycentric
// tolerance (1e−5) isn't kept
f32 rayTriangle(core::Vec3 o, core::Vec3 d, core::Vec3 a, core::Vec3 b, core::Vec3 c) {
    const core::Vec3 e1 = b - a, e2 = c - a;
    const core::Vec3 p = core::cross(d, e2);
    const f32 det = core::dot(e1, p);
    if (det < 1e-12f) return -1.0f;
    const f32 inv = 1.0f / det;
    const core::Vec3 s = o - a;
    const f32 u = core::dot(s, p) * inv;
    if (u < 0.0f || u > 1.0f) return -1.0f;
    const core::Vec3 q = core::cross(s, e1);
    const f32 v = core::dot(d, q) * inv;
    if (v < 0.0f || u + v > 1.0f) return -1.0f;
    const f32 t = core::dot(e2, q) * inv;
    return t < 0.0f || t > 1.0f ? -1.0f : t;
}

core::Vec3 mulPoint(const core::Mat4& m, core::Vec3 p) {
    return {m.at(0, 0) * p.x + m.at(0, 1) * p.y + m.at(0, 2) * p.z + m.at(0, 3),
            m.at(1, 0) * p.x + m.at(1, 1) * p.y + m.at(1, 2) * p.z + m.at(1, 3),
            m.at(2, 0) * p.x + m.at(2, 1) * p.y + m.at(2, 2) * p.z + m.at(2, 3)};
}

}  // namespace

bool World::rayCast(core::Vec3 origin, core::Vec3 delta, u64 mask, Hit& hit) const {
    const core::Vec3 end = origin + delta;
    const core::Vec3 lo{std::min(origin.x, end.x), std::min(origin.y, end.y), std::min(origin.z, end.z)};
    const core::Vec3 hi{std::max(origin.x, end.x), std::max(origin.y, end.y), std::max(origin.z, end.z)};
    bool found = false;
    hit.fraction = 1;
    for (const MeshShape& s : shapes_) {
        if (!(s.queryFlags & mask)) continue;
        if (hi.x < s.boxMin.x || s.boxMax.x < lo.x || hi.y < s.boxMin.y || s.boxMax.y < lo.y || hi.z < s.boxMin.z ||
            s.boxMax.z < lo.z)
            continue;
        for (const Element& e : s.mesh->elements) {
            for (size_t t = 0; t + 2 < e.triangles.size(); t += 3) {
                const f32 f = rayTriangle(origin, delta, s.points[e.triangles[t]], s.points[e.triangles[t + 1]],
                                          s.points[e.triangles[t + 2]]);
                if (f < 0.0f || (found && !(f < hit.fraction))) continue;
                hit.fraction = f;
                hit.point = origin + delta * f;
                hit.objectKey = s.objectKey;
                // 0x645540: the element's material slot in the MOTION component's .mat, its .mta's
                // sound id; 0 past the list or for an empty slot
                hit.soundMaterial = e.materialId < s.sounds->size() ? (*s.sounds)[e.materialId] : 0;
                // 0x645280: the triangle's layer-0 game material, 0 when the .geo has none
                hit.gameMaterial = t / 3 < e.gameMaterials.size() ? e.gameMaterials[t / 3] : 0;
                found = true;
            }
        }
    }
    return found;
}

void World::rayCastEach(core::Vec3 origin, core::Vec3 delta, u64 mask, const std::function<bool(u32)>& use,
                        std::vector<Hit>& hits) const {
    const core::Vec3 end = origin + delta;
    const core::Vec3 lo{std::min(origin.x, end.x), std::min(origin.y, end.y), std::min(origin.z, end.z)};
    const core::Vec3 hi{std::max(origin.x, end.x), std::max(origin.y, end.y), std::max(origin.z, end.z)};
    for (const MeshShape& s : shapes_) {
        if (!(s.queryFlags & mask)) continue;
        if (hi.x < s.boxMin.x || s.boxMax.x < lo.x || hi.y < s.boxMin.y || s.boxMax.y < lo.y || hi.z < s.boxMin.z ||
            s.boxMax.z < lo.z)
            continue;
        if (!use(s.objectKey)) continue;
        for (const Element& e : s.mesh->elements) {
            for (size_t t = 0; t + 2 < e.triangles.size(); t += 3) {
                const core::Vec3 a = s.points[e.triangles[t]], b = s.points[e.triangles[t + 1]], c = s.points[e.triangles[t + 2]];
                const f32 f = rayTriangle(origin, delta, a, b, c);
                if (f < 0.0f) continue;
                Hit h;
                h.fraction = f;
                h.point = origin + delta * f;
                h.normal = core::normalize(core::cross(b - a, c - b));
                h.objectKey = s.objectKey;
                h.soundMaterial = e.materialId < s.sounds->size() ? (*s.sounds)[e.materialId] : 0;
                h.gameMaterial = t / 3 < e.gameMaterials.size() ? e.gameMaterials[t / 3] : 0;
                h.shape = &s;
                hits.push_back(h);
            }
        }
    }
}

World buildWorld(const big::Library& lib, const std::vector<k3d::SceneMotionObject>& objects) {
    World world;
    std::unordered_map<u32, std::shared_ptr<const World::Mesh>> meshes;
    std::unordered_map<u32, std::shared_ptr<const std::vector<u32>>> lists;
    std::unordered_map<u32, u32> sounds;
    auto soundOf = [&](u32 mta) -> u32 {
        if (!mta) return 0;
        if (auto it = sounds.find(mta); it != sounds.end()) return it->second;
        u32 id = 0;
        try {
            auto bytes = lib.read(mta);
            if (!bytes) throw core::LoadError("not in any archive");
            id = k3d::parseMaterial(res::Resource(std::move(*bytes))).soundTypeId;
        } catch (const std::exception& e) {
            LOG_WARN("motion: material %08X (%s): %s", mta, lib.nameOf(mta).c_str(), e.what());
        }
        sounds[mta] = id;
        return id;
    };
    auto listOf = [&](u32 mat) -> std::shared_ptr<const std::vector<u32>> {
        if (auto it = lists.find(mat); it != lists.end()) return it->second;
        auto l = std::make_shared<std::vector<u32>>();
        if (mat) {
            try {
                auto bytes = lib.read(mat);
                if (!bytes) throw core::LoadError("not in any archive");
                for (u32 mta : k3d::parseMaterialList(res::Resource(std::move(*bytes)))) l->push_back(soundOf(mta));
            } catch (const std::exception& e) {
                LOG_WARN("motion: material list %08X (%s): %s", mat, lib.nameOf(mat).c_str(), e.what());
            }
        }
        lists[mat] = l;
        return l;
    };
    auto meshOf = [&](u32 geo) -> std::shared_ptr<const World::Mesh> {
        if (auto it = meshes.find(geo); it != meshes.end()) return it->second;
        std::shared_ptr<World::Mesh> m;
        try {
            auto bytes = lib.read(geo);
            if (!bytes) throw core::LoadError("not in any archive");
            const k3d::Visual visual = k3d::parseVisual(res::Resource(std::move(*bytes)));
            if (visual.type != k3d::VisualType::Mesh) throw core::LoadError("not a mesh");
            m = std::make_shared<World::Mesh>();
            m->points = visual.mesh.points;
            for (size_t ei = 0; ei < visual.mesh.elements.size(); ei++) {
                const k3d::Element& src = visual.mesh.elements[ei];
                World::Element e;
                e.materialId = src.materialId;
                if (ei < visual.mesh.triangleMaterials.size())
                    for (const auto& ids : visual.mesh.triangleMaterials[ei]) e.gameMaterials.push_back(ids.first);
                for (const k3d::Triangle& t : src.triangles)
                    for (u16 p : t.point) {
                        if (p >= m->points.size()) throw core::LoadError("triangle index out of range");
                        e.triangles.push_back(p);
                    }
                m->elements.push_back(std::move(e));
            }
        } catch (const std::exception& e) {
            LOG_WARN("motion: mesh %08X (%s): %s", geo, lib.nameOf(geo).c_str(), e.what());
        }
        meshes[geo] = m;
        return m;
    };
    for (const k3d::SceneMotionObject& o : objects) {
        File file;
        try {
            auto bytes = lib.read(o.mtnKey);
            if (!bytes) throw core::LoadError("not in any archive");
            file = parseFile(res::Resource(std::move(*bytes)));
        } catch (const std::exception& e) {
            LOG_WARN("motion: %08X (%s) of %s: %s", o.mtnKey, lib.nameOf(o.mtnKey).c_str(), lib.nameOf(o.objectKey).c_str(),
                     e.what());
            world.objects_[o.objectKey].whole = false;
            continue;
        }
        World::Object& object = world.objects_[o.objectKey];
        object.transform = o.transform;
        for (const Body& b : file.bodies) {
            for (const Shape& s : b.shapes) {
                World::MeshShape ms;
                ms.objectKey = o.objectKey;
                ms.mesh = s.type == Shape::Mesh && s.geoKey ? meshOf(s.geoKey) : nullptr;
                if (!ms.mesh) {
                    object.whole = false;  // a sphere, box, capsule or hull, or a mesh not read
                    continue;
                }
                // (the body at its object, the shape at m_transformInBody in it [I])
                const core::Mat4 m = o.transform * s.transform();
                ms.points.reserve(ms.mesh->points.size());
                constexpr f32 inf = std::numeric_limits<f32>::infinity();
                ms.boxMin = {inf, inf, inf};
                ms.boxMax = {-inf, -inf, -inf};
                for (const core::Vec3& p : ms.mesh->points) {
                    const core::Vec3 w = mulPoint(m, p);
                    ms.points.push_back(w);
                    ms.boxMin = {std::min(ms.boxMin.x, w.x), std::min(ms.boxMin.y, w.y), std::min(ms.boxMin.z, w.z)};
                    ms.boxMax = {std::max(ms.boxMax.x, w.x), std::max(ms.boxMax.y, w.y), std::max(ms.boxMax.z, w.z)};
                }
                ms.queryFlags = queryFlags(s);
                ms.sounds = listOf(file.matKey);
                object.flags |= ms.queryFlags;
                object.meshes = true;
                world.shapes_.push_back(std::move(ms));
            }
        }
    }
    return world;
}

}  // namespace motion
