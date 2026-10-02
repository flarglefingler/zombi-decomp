#include "cob/cob.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <unordered_map>

#include "big/archive.h"
#include "core/log.h"
#include "k3d/light.h"  // readModifierHeader
#include "k3d/scene.h"
#include "mth/wml.h"

namespace cob {

CobFile parseCob(const res::Resource& resource) {
    resource.expectTag("COB");
    const u32 v = resource.version();
    res::Reader r(resource.data());
    const k3d::ModifierHeader header = k3d::readModifierHeader(r);  // 0x6ECC80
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
    if (v >= 4 && v <= 0x1A) throw core::LoadError(core::format("COB version %u with navmesh data not supported", v));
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

Geometry buildGeometry(const k3d::GeometricMesh& mesh) {
    Geometry g;
    g.points = mesh.points;
    g.elements.resize(mesh.elements.size());
    for (size_t i = 0; i < mesh.elements.size(); i++) {
        const k3d::Element& src = mesh.elements[i];
        Geometry::Element& e = g.elements[i];
        e.materialId = src.materialId;
        e.flags = src.flags;
        e.triangles.resize(src.triangles.size());
        for (size_t t = 0; t < src.triangles.size(); t++) {
            for (int k = 0; k < 3; k++) {
                const u16 p = src.triangles[t].point[k];
                if (p >= g.points.size()) throw core::LoadError("collision triangle index out of range");
                e.triangles[t][k] = p;
            }
        }
        e.normals = src.faceNormals;
        for (core::Vec3& n : e.normals) {  // 0x7BA650 snaps them in place before its first use
            if (!(1e-5f <= std::fabs(n.x))) n.x = 0;
            if (!(1e-5f <= std::fabs(n.y))) n.y = 0;
            if (!(1e-5f <= std::fabs(n.z))) n.z = 0;
        }
        g.firstTriangle.push_back(g.triangleCount);
        g.triangleCount += u32(e.triangles.size());
    }
    if (g.triangleCount == 0) throw core::LoadError("collision mesh without triangles");
    g.materials = mesh.triangleMaterials;
    g.octree = mesh.octree;
    // The bounding volume (the loader's +0x10): the stored box or sphere, else the points' box
    constexpr f32 inf = std::numeric_limits<f32>::infinity();
    g.boundsMin = {inf, inf, inf};
    g.boundsMax = {-inf, -inf, -inf};
    for (const core::Vec3& p : g.points) {
        g.boundsMin = {std::min(g.boundsMin.x, p.x), std::min(g.boundsMin.y, p.y), std::min(g.boundsMin.z, p.z)};
        g.boundsMax = {std::max(g.boundsMax.x, p.x), std::max(g.boundsMax.y, p.y), std::max(g.boundsMax.z, p.z)};
    }
    if (mesh.tailRead && mesh.gpu.boundsType == 1) {
        g.boundsMin = mesh.gpu.boundsCenter - mesh.gpu.boundsHalf;
        g.boundsMax = mesh.gpu.boundsCenter + mesh.gpu.boundsHalf;
    } else if (mesh.tailRead && mesh.gpu.boundsType == 0) {
        const f32 r = mesh.gpu.boundsRadius;
        g.boundsMin = mesh.gpu.boundsCenter - core::Vec3{r, r, r};
        g.boundsMax = mesh.gpu.boundsCenter + core::Vec3{r, r, r};
    }
    return g;
}

void transformBox(const mth::TrMatrix& m, core::Vec3 lo, core::Vec3 hi, core::Vec3& outLo, core::Vec3& outHi) {
    constexpr f32 inf = std::numeric_limits<f32>::infinity();
    outLo = {inf, inf, inf};
    outHi = {-inf, -inf, -inf};
    for (int c = 0; c < 8; c++) {
        const core::Vec3 p{c & 1 ? hi.x : lo.x, c & 2 ? hi.y : lo.y, c & 4 ? hi.z : lo.z};
        const core::Vec3 w = mth::mulPoint(m, p);
        outLo = {std::min(outLo.x, w.x), std::min(outLo.y, w.y), std::min(outLo.z, w.z)};
        outHi = {std::max(outHi.x, w.x), std::max(outHi.y, w.y), std::max(outHi.z, w.z)};
    }
}

void World::query(core::Vec3 lo, core::Vec3 hi, std::vector<const Instance*>& out) const {
    for (const Instance& i : instances) {
        if (i.boxMax.x < lo.x || i.boxMin.x > hi.x || i.boxMax.y < lo.y || i.boxMin.y > hi.y || i.boxMax.z < lo.z ||
            i.boxMin.z > hi.z)
            continue;
        out.push_back(&i);
    }
}

namespace {
bool ignoredBy(const std::vector<u32>* ignored, u32 objectKey) {
    return ignored && std::find(ignored->begin(), ignored->end(), objectKey) != ignored->end();
}
}  // namespace

bool World::sphereCast(core::Vec3 origin, core::Vec3 delta, f32 radius, RayHit& hit, const std::vector<u32>* ignored) const {
    const core::Vec3 end = origin + delta;
    const core::Vec3 lo{std::min(origin.x, end.x) - radius, std::min(origin.y, end.y) - radius, std::min(origin.z, end.z) - radius};
    const core::Vec3 hi{std::max(origin.x, end.x) + radius, std::max(origin.y, end.y) + radius, std::max(origin.z, end.z) + radius};
    std::vector<const Instance*> candidates;
    query(lo, hi, candidates);
    bool found = false;
    hit.fraction = 1;
    const mth::wml::Sphere sphere{origin, radius};
    for (const Instance* inst : candidates) {
        if (!inst->active || !(inst->cob.mdfFlags & 2) || inst->cob.type != 0 || !inst->geometry) continue;
        if (ignoredBy(ignored, inst->objectKey)) continue;
        const Geometry& g = *inst->geometry;
        for (size_t e = 0; e < g.elements.size(); e++) {
            const Geometry::Element& el = g.elements[e];
            for (size_t t = 0; t < el.triangles.size(); t++) {
                const core::Vec3 a = mth::mulPoint(inst->matrix, g.points[el.triangles[t][0]]);
                const core::Vec3 b = mth::mulPoint(inst->matrix, g.points[el.triangles[t][1]]);
                const core::Vec3 c = mth::mulPoint(inst->matrix, g.points[el.triangles[t][2]]);
                // [I] The stand-in leaves out the triangles out of the sweep's box and those without an
                // area (for which the swept test answers "touching" wherever they are)
                if (std::max({a.x, b.x, c.x}) < lo.x || std::min({a.x, b.x, c.x}) > hi.x || std::max({a.y, b.y, c.y}) < lo.y ||
                    std::min({a.y, b.y, c.y}) > hi.y || std::max({a.z, b.z, c.z}) < lo.z || std::min({a.z, b.z, c.z}) > hi.z)
                    continue;
                const core::Vec3 n = core::cross(b - a, c - a);
                if (core::dot(n, n) == 0.0f) continue;
                const mth::wml::Triangle tri{a, b - a, c - a};
                f32 time = 0;
                int quantity = 0;
                core::Vec3 points[6];
                if (!mth::wml::findIntersection(tri, {0, 0, 0}, sphere, delta, time, 1.0f, quantity, points)) continue;
                if (time < 0.0f) time = 0.0f;  // already touching (666 / 667 with −1)
                if (time > hit.fraction || (found && time == hit.fraction)) continue;
                hit.fraction = time;
                hit.point = quantity > 0 ? points[0] : origin + delta * time;
                hit.normal = core::normalize(n);
                hit.cob = inst;
                found = true;
            }
        }
    }
    return found;
}

void World::rayCastEach(core::Vec3 origin, core::Vec3 delta, std::vector<RayHit>& hits,
                        const std::vector<u32>* ignored) const {
    const core::Vec3 end = origin + delta;
    const core::Vec3 lo{std::min(origin.x, end.x), std::min(origin.y, end.y), std::min(origin.z, end.z)};
    const core::Vec3 hi{std::max(origin.x, end.x), std::max(origin.y, end.y), std::max(origin.z, end.z)};
    std::vector<const Instance*> candidates;
    query(lo, hi, candidates);
    for (const Instance* inst : candidates) {
        // What the DYN collides with (dyn.cpp, collideCandidates)
        if (!inst->active || !(inst->cob.mdfFlags & 2) || inst->cob.type != 0 || !inst->geometry) continue;
        if (ignoredBy(ignored, inst->objectKey)) continue;
        const Geometry& g = *inst->geometry;
        RayHit hit;
        bool found = false;
        for (size_t e = 0; e < g.elements.size(); e++) {
            const Geometry::Element& el = g.elements[e];
            if (el.normals.empty()) continue;
            for (size_t t = 0; t < el.triangles.size(); t++) {
                const core::Vec3 n = core::normalize(mth::mulVector(inst->matrix, el.normals[t]));
                const f32 dn = core::dot(n, delta);
                if (!(dn < 0.0f)) continue;  // the front only
                const core::Vec3 a = mth::mulPoint(inst->matrix, g.points[el.triangles[t][0]]);
                const core::Vec3 b = mth::mulPoint(inst->matrix, g.points[el.triangles[t][1]]);
                const core::Vec3 c = mth::mulPoint(inst->matrix, g.points[el.triangles[t][2]]);
                const f32 f = core::dot(n, a - origin) / dn;
                if (f < 0.0f || f > hit.fraction) continue;
                const core::Vec3 p = origin + delta * f;
                // Inside: p on the inner side of each edge
                if (core::dot(core::cross(b - a, p - a), n) < 0.0f || core::dot(core::cross(c - b, p - b), n) < 0.0f ||
                    core::dot(core::cross(a - c, p - c), n) < 0.0f)
                    continue;
                hit.point = p;
                hit.normal = n;
                hit.fraction = f;
                hit.cob = inst;
                hit.element = u32(e);
                hit.triangle = u32(t);
                found = true;
            }
        }
        if (found) hits.push_back(hit);
    }
}

size_t World::triangleCount() const {
    size_t n = 0;
    for (const Instance& i : instances) n += i.geometry ? i.geometry->triangleCount : 0;
    return n;
}

World buildWorld(const big::Library& lib, const std::vector<k3d::SceneCollisionObject>& objects) {
    World world;
    std::unordered_map<u32, std::shared_ptr<const Geometry>> geometries;
    std::unordered_map<u32, std::shared_ptr<const GameMaterialList>> lists;
    auto list = [&](u32 key) -> std::shared_ptr<const GameMaterialList> {
        if (!key) return nullptr;
        if (auto it = lists.find(key); it != lists.end()) return it->second;
        std::shared_ptr<const GameMaterialList> l;
        try {
            auto bytes = lib.read(key);
            if (!bytes) throw core::LoadError("not in any archive");
            l = std::make_shared<GameMaterialList>(parseGameMaterialList(res::Resource(std::move(*bytes))));
        } catch (const std::exception& e) {
            LOG_WARN("game materials %08X (%s): %s", key, lib.nameOf(key).c_str(), e.what());
        }
        lists[key] = l;
        return l;
    };
    for (const k3d::SceneCollisionObject& o : objects) {
        try {
            auto bytes = lib.read(o.coiKey);
            if (!bytes) throw core::LoadError("not in any archive");
            Instance inst;
            inst.objectKey = o.objectKey;
            inst.coiKey = o.coiKey;
            inst.name = lib.nameOf(o.objectKey);
            inst.cob = parseCob(res::Resource(std::move(*bytes)));
            inst.matrix = o.transform;
            inst.oldMatrix = o.transform;
            inst.controlFlags = o.controlFlags;
            inst.active = (o.controlFlags & 0x400) && !(o.controlFlags & 0x20000000);
            if (!inst.cob.geoKey) throw core::LoadError("no collision mesh");
            auto it = geometries.find(inst.cob.geoKey);
            if (it == geometries.end()) {
                std::shared_ptr<const Geometry> g;
                try {
                    auto geo = lib.read(inst.cob.geoKey);
                    if (!geo) throw core::LoadError("not in any archive");
                    const k3d::Visual visual = k3d::parseVisual(res::Resource(std::move(*geo)));
                    if (visual.type != k3d::VisualType::Mesh) throw core::LoadError("not a mesh");
                    g = std::make_shared<Geometry>(buildGeometry(visual.mesh));
                } catch (const std::exception& e) {
                    LOG_WARN("collision mesh %08X (%s): %s", inst.cob.geoKey, lib.nameOf(inst.cob.geoKey).c_str(), e.what());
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
            LOG_WARN("collision object %08X (%s) of %08X (%s): %s", o.coiKey, lib.nameOf(o.coiKey).c_str(), o.objectKey,
                     lib.nameOf(o.objectKey).c_str(), e.what());
        }
    }
    return world;
}

}  // namespace cob
