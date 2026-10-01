#include "k3d/scene.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <unordered_map>
#include <functional>
#include <cstring>

#include "core/log.h"
#include "obj/group.h"
#include "obj/object.h"
#include "wor/group.h"
#include "wor/world.h"

namespace k3d {

std::optional<res::Resource> Assets::load(u32 key) {
    auto bytes = lib_.read(key);
    if (!bytes) throw core::LoadError(core::format("key %08X not in any archive", key));
    return res::Resource(std::move(*bytes));
}

bool Assets::failedBefore(u32 key) { return failed_.count(key) != 0; }

void Assets::markFailed(u32 key, const char* what, const std::exception& e) {
    if (failed_.insert(key).second) {
        LOG_WARN("%s %08X (%s): %s", what, key, lib_.nameOf(key).c_str(), e.what());
    }
}

std::shared_ptr<const VisualInstance> Assets::visualInstance(u32 viiKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = visualInstances_.find(viiKey); it != visualInstances_.end()) return it->second;
    if (failedBefore(viiKey)) return nullptr;
    try {
        auto vi = std::make_shared<const VisualInstance>(parseVisualInstance(*load(viiKey)));
        visualInstances_.emplace(viiKey, vi);
        return vi;
    } catch (const std::exception& e) {
        markFailed(viiKey, "visual instance", e);
        return nullptr;
    }
}

std::shared_ptr<const Assets::Mesh> Assets::mesh(u32 visualKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = meshes_.find(visualKey); it != meshes_.end()) return it->second;
    if (failedBefore(visualKey)) return nullptr;
    try {
        u32 key = visualKey;
        auto resource = load(key);
        Visual visual = parseVisual(*resource);
        if (visual.type == VisualType::Lod) {
            lodSets_[visualKey] = std::make_shared<LodSet>(visual.lod);
            key = visual.lod.levels[0];
            resource = load(key);
            visual = parseVisual(*resource);
            if (visual.type != VisualType::Mesh) throw core::LoadError("LOD level isn't a mesh");
        }
        auto m = std::make_shared<Mesh>();
        m->render = buildRenderMesh(visual.mesh);
        if (visual.mesh.skin) {
            m->skin = visual.mesh.skin;
            m->skinned = buildSkinnedRenderMesh(visual.mesh);
        }
        for (const res::Ref& ref : resource->refs()) {
            auto bytes = lib_.read(ref.key);
            if (bytes && bytes->size() >= 0x18 && std::memcmp(bytes->data() + 0x14, "MAT_", 4) == 0) {
                m->materialListKey = ref.key;
                break;
            }
        }
        meshes_[visualKey] = m;
        return m;
    } catch (const std::exception& e) {
        markFailed(visualKey, "mesh", e);
        return nullptr;
    }
}

std::shared_ptr<const LodSet> Assets::lodSet(u32 visualKey) {
    if (!mesh(visualKey)) return nullptr;  // which reads the set
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = lodSets_.find(visualKey);
    return it != lodSets_.end() ? it->second : nullptr;
}

std::shared_ptr<const std::vector<u32>> Assets::materialList(u32 key) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = materialLists_.find(key); it != materialLists_.end()) return it->second;
    if (failedBefore(key)) return nullptr;
    try {
        auto list = std::make_shared<std::vector<u32>>(parseMaterialList(*load(key)));
        materialLists_[key] = list;
        return list;
    } catch (const std::exception& e) {
        markFailed(key, "material list", e);
        return nullptr;
    }
}

std::shared_ptr<const Material> Assets::material(u32 key) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = materials_.find(key); it != materials_.end()) return it->second;
    if (failedBefore(key)) return nullptr;
    try {
        auto m = std::make_shared<Material>(parseMaterial(*load(key)));
        materials_[key] = m;
        return m;
    } catch (const std::exception& e) {
        markFailed(key, "material", e);
        return nullptr;
    }
}

std::shared_ptr<const Assets::Texture> Assets::texture(u32 texKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = textures_.find(texKey); it != textures_.end()) return it->second;
    if (failedBefore(texKey)) return nullptr;
    try {
        auto t = std::make_shared<Texture>();
        t->desc = parseTex(*load(texKey));
        t->data = parseTdt(*load(t->desc.tdtKey));
        textures_[texKey] = t;
        return t;
    } catch (const std::exception& e) {
        markFailed(texKey, "texture", e);
        return nullptr;
    }
}

std::shared_ptr<const Light> Assets::light(u32 ligKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = lights_.find(ligKey); it != lights_.end()) return it->second;
    if (failedBefore(ligKey)) return nullptr;
    try {
        auto l = std::make_shared<Light>(parseLight(*load(ligKey)));
        lights_[ligKey] = l;
        return l;
    } catch (const std::exception& e) {
        markFailed(ligKey, "light", e);
        return nullptr;
    }
}

std::shared_ptr<const LensFlare> Assets::lensFlare(u32 lnsKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = lensFlares_.find(lnsKey); it != lensFlares_.end()) return it->second;
    if (failedBefore(lnsKey)) return nullptr;
    try {
        auto f = std::make_shared<const LensFlare>(parseLensFlare(*load(lnsKey)));
        lensFlares_.emplace(lnsKey, f);
        return f;
    } catch (const std::exception& e) {
        markFailed(lnsKey, "lens flare", e);
        return nullptr;
    }
}

std::shared_ptr<const Curve> Assets::curve(u32 crvKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = curves_.find(crvKey); it != curves_.end()) return it->second;
    if (failedBefore(crvKey)) return nullptr;
    try {
        auto c = std::make_shared<Curve>(parseCurve(*load(crvKey)));
        curves_[crvKey] = c;
        return c;
    } catch (const std::exception& e) {
        markFailed(crvKey, "curve", e);
        return nullptr;
    }
}

namespace {

bool hasTag(const std::vector<u8>& bytes, const char* tag) {
    return bytes.size() >= 0x18 && std::memcmp(bytes.data() + 0x14, tag, std::strlen(tag)) == 0 &&
           (std::strlen(tag) == 4 || bytes[0x14 + std::strlen(tag)] == 0);
}

// world -> its .mdf (modifier list) -> .lml (lightmap list) and .rdp (world-wide render
// parameters, reference role 0x10028: component class 40 with flag 0x10000)
void collectWorldModifiers(const big::Library& lib, const wor::World& world, LightmapList& out, size_t& lists,
                           std::vector<SceneRenderParams>& renderParams) {
    for (const res::Ref& ref : world.refs) {
        auto mdf = lib.read(ref.key);
        if (!mdf || !hasTag(*mdf, "MDF_")) continue;
        const res::Resource mdfResource(std::move(*mdf));  // keep alive: the loop borrows its refs
        for (const res::Ref& mref : mdfResource.refs()) {
            auto bytes = lib.read(mref.key);
            if (!bytes) continue;
            try {
                if (hasTag(*bytes, "LML")) {
                    LightmapList list = parseLightmapList(res::Resource(std::move(*bytes)));
                    out.insert(list.begin(), list.end());
                    lists++;
                } else if (hasTag(*bytes, "RDP")) {
                    SceneRenderParams sp;
                    sp.objectKey = mref.key;
                    sp.params = wor::parseRenderParams(res::Resource(std::move(*bytes)));
                    renderParams.push_back(std::move(sp));
                }
            } catch (const std::exception& e) {
                LOG_WARN("modifier %08X (%s): %s", mref.key, lib.nameOf(mref.key).c_str(), e.what());
            }
        }
    }
}

// An object's bounding volume for placing it in sectors (0x63DB30 with flag 4): its components'
// volumes (vt+0x4C), the first as it is, two or more as one box around their boxes (vt+0x2C,
// 0xB6ECF0). A visual gives its geometry's volume (the visual instance's +0x60, shared with the
// visual's +0x10: the box stored in the .geo for nearly every mesh; RenderMesh::volume), a light
// its volume (0x506800). Particle systems and lens flares give none here: their volumes aren't
// traced.
struct ObjectVolume {
    enum class Kind { None, Sphere, Box, Cone, Infinite } kind = Kind::None;
    core::Vec3 center;  // object space
    core::Vec3 half;    // box; a sphere's radius is half.x
    f32 far = 0, angle = 0;  // cone: along the object's Y axis
    bool merged = false;

    // The object-space box around the volume (vt+0x2C).
    void box(core::Vec3& lo, core::Vec3& hi) const {
        if (kind == Kind::Sphere) {
            lo = center - core::Vec3{half.x, half.x, half.x};
            hi = center + core::Vec3{half.x, half.x, half.x};
        } else if (kind == Kind::Cone) {  // the cone's box about +Y (see coneBox)
            const f32 r = far * std::sin(angle);
            lo = {-r, 0, -r};
            hi = {r, far, r};
        } else {
            lo = center - half;
            hi = center + half;
        }
    }

    void add(const ObjectVolume& v) {
        if (kind == Kind::None) {
            *this = v;
            return;
        }
        if (kind == Kind::Infinite) return;
        if (v.kind == Kind::Infinite) {  // only replaces a merged box (0x63DB30)
            if (merged) *this = v;
            return;
        }
        core::Vec3 lo, hi, vlo, vhi;
        box(lo, hi);
        v.box(vlo, vhi);
        lo = {std::min(lo.x, vlo.x), std::min(lo.y, vlo.y), std::min(lo.z, vlo.z)};
        hi = {std::max(hi.x, vhi.x), std::max(hi.y, vhi.y), std::max(hi.z, vhi.z)};
        kind = Kind::Box;
        center = (lo + hi) * 0.5f;
        half = hi - center;
        merged = true;
    }
};

// A cone's world box as the forward light pick computes it (0xB797B0; render/metal/lights.mm coneBounds):
// the apex and the discs at far·cos(a) and far along the axis.
WorldBox coneBox(core::Vec3 apex, core::Vec3 axis, f32 length, f32 angle) {
    axis = core::normalize(axis);
    const f32 r1 = length * std::sin(angle), d1 = length * std::cos(angle);
    const f32 r2 = angle <= 1e-7f ? 0.0f : r1 - (length - d1) / std::tan(angle);
    const core::Vec3 span{std::sqrt(std::max(0.0f, 1.0f - axis.x * axis.x)), std::sqrt(std::max(0.0f, 1.0f - axis.y * axis.y)),
                          std::sqrt(std::max(0.0f, 1.0f - axis.z * axis.z))};
    core::Vec3 lo = apex, hi = apex;
    const std::pair<f32, f32> discs[2] = {{d1, r1}, {length, r2}};
    for (auto [d, r] : discs) {
        const core::Vec3 c = apex + axis * d;
        lo = {std::min(lo.x, c.x - span.x * r), std::min(lo.y, c.y - span.y * r), std::min(lo.z, c.z - span.z * r)};
        hi = {std::max(hi.x, c.x + span.x * r), std::max(hi.y, c.y + span.y * r), std::max(hi.z, c.z + span.z * r)};
    }
    return {(lo + hi) * 0.5f, (hi - lo) * 0.5f};
}

// The world box of an object's volume (sphere: centre moved, radius unscaled, 0xB668D0; box:
// |M| x half-size, 0xB705D0, with its axes for the tree's plane tests).
WorldBox worldBox(const ObjectVolume& v, const core::Mat4& m) {
    if (v.kind == ObjectVolume::Kind::Cone) return coneBox({m.m[12], m.m[13], m.m[14]}, {m.m[4], m.m[5], m.m[6]}, v.far, v.angle);
    const core::Vec3 c = m.transformPoint(v.center);
    if (v.kind == ObjectVolume::Kind::Sphere) return {c, {v.half.x, v.half.x, v.half.x}, v.half.x};
    const core::Vec3 h = v.half;
    WorldBox b{c,
               {std::fabs(m.at(0, 0)) * h.x + std::fabs(m.at(0, 1)) * h.y + std::fabs(m.at(0, 2)) * h.z,
                std::fabs(m.at(1, 0)) * h.x + std::fabs(m.at(1, 1)) * h.y + std::fabs(m.at(1, 2)) * h.z,
                std::fabs(m.at(2, 0)) * h.x + std::fabs(m.at(2, 1)) * h.y + std::fabs(m.at(2, 2)) * h.z}};
    b.axes = {core::Vec3{m.m[0], m.m[1], m.m[2]} * h.x, core::Vec3{m.m[4], m.m[5], m.m[6]} * h.y,
              core::Vec3{m.m[8], m.m[9], m.m[10]} * h.z};
    b.oriented = true;
    return b;
}

// A light's volume (0x506800) in the object's space: omni and direct lights a sphere of the far
// radius (0x50A650), spots a cone (0xB781C0), box environment lights a box (the far box, taken as
// its half-size), spheric ones a sphere, types 2 and 8 an infinite volume (0x50A3D0). The other
// types aren't drawn.
ObjectVolume lightVolume(const Light& l) {
    ObjectVolume v;
    switch (u8(l.type)) {
        case u8(LightType::Omni):
        case u8(LightType::Direct):
            v.kind = ObjectVolume::Kind::Sphere;
            v.half = {l.farRadius, l.farRadius, l.farRadius};
            break;
        case u8(LightType::Spot):
            v.kind = ObjectVolume::Kind::Cone;
            v.far = l.farRadius;
            v.angle = l.bigAlpha;
            break;
        case u8(LightType::BoxEnv):
            v.kind = ObjectVolume::Kind::Box;
            v.half = l.boxFar;
            break;
        case u8(LightType::SphericEnv):  // 0x506800 case 7: a sphere (+0x54, taken as the far radius)
            v.kind = ObjectVolume::Kind::Sphere;
            v.half = {l.farRadius, l.farRadius, l.farRadius};
            break;
        case 2:
        case u8(LightType::InfiniteEnv):
            v.kind = ObjectVolume::Kind::Infinite;
            break;
        default:
            break;
    }
    return v;
}

}  // namespace

Scene buildScene(Assets& assets, const std::vector<u32>& worldKeys) {
    Scene scene;
    std::vector<core::Vec3> positions;
    const big::Library& lib = assets.library();

    // Lightmap lists first: the lighting layer can come after the geometry layer.
    LightmapList lightmaps;
    std::vector<wor::World> worlds;
    // The kit worlds (MAP_kit.wog, which the mission states pull in through their Common group):
    // their objects are templates the game clones and aren't placed, but their world modifiers
    // are global render settings like any other's; _kit_RDP's Culling.rdp sets the camera's clip
    // planes. They load first, like the Common group.
    for (u32 worldKey : wor::kitWorlds(lib)) {
        if (std::find(worldKeys.begin(), worldKeys.end(), worldKey) != worldKeys.end()) continue;
        try {
            auto bytes = lib.read(worldKey);
            if (!bytes) continue;
            const wor::World kit = wor::parse(worldKey, res::Resource(std::move(*bytes)));
            size_t lists = 0;
            LightmapList unused;
            collectWorldModifiers(lib, kit, unused, lists, scene.worldModifiers);
        } catch (const std::exception& e) {
            LOG_WARN("kit world %08X: %s", worldKey, e.what());
        }
    }
    for (u32 worldKey : worldKeys) {
        try {
            auto bytes = lib.read(worldKey);
            if (!bytes) throw core::LoadError("not in any archive");
            worlds.push_back(wor::parse(worldKey, res::Resource(std::move(*bytes))));
            if (!scene.settings && worlds.back().settings) scene.settings = worlds.back().settings;
            collectWorldModifiers(lib, worlds.back(), lightmaps, scene.lightmapLists, scene.worldModifiers);
        } catch (const std::exception& e) {
            LOG_ERROR("world %08X: %s", worldKey, e.what());
        }
    }
    // The sectors and portals (0x6EB110, 0x6028F0), before the objects are placed in them
    scene.sectors.build(worlds);

    // Every object: the ones the worlds list, and the members of the prefab groups they carry
    // (component class 4). Members are in world space and no world lists them; groups nest.
    struct Loaded {
        u32 key;
        obj::Object object;
        core::Mat4 world;  // the object's transform composed with its father's
        bool placed = false;
        int rendered = -1;  // -1 not worked out yet
    };
    std::vector<Loaded> objects;
    std::unordered_map<u32, size_t> byKey;
    std::unordered_set<u32> queued;
    for (const wor::World& world : worlds) {
        LOG_INFO("world %08X %s: %zu objects", world.key, lib.nameOf(world.key).c_str(), world.objectKeys.size());
        std::vector<u32> queue(world.objectKeys.rbegin(), world.objectKeys.rend());
        while (!queue.empty()) {
            const u32 objectKey = queue.back();
            queue.pop_back();
            if (!queued.insert(objectKey).second) continue;
            scene.objectCount++;
            try {
                auto bytes = lib.read(objectKey);
                if (!bytes) throw core::LoadError("not in any archive");
                obj::Object o = obj::parse(res::Resource(std::move(*bytes)));
                if (const res::Ref* grp = o.component(obj::kComponentGroup)) {
                    try {
                        auto gbytes = lib.read(grp->key);
                        if (!gbytes) throw core::LoadError("not in any archive");
                        obj::Group group = obj::parseGroup(res::Resource(std::move(*gbytes)));
                        scene.groups++;
                        for (auto it = group.members.rbegin(); it != group.members.rend(); ++it) {
                            if (!it->key) continue;
                            queue.push_back(it->key);
                            scene.groupMembers++;
                        }
                    } catch (const std::exception& e) {
                        LOG_WARN("group %08X (%s): %s", grp->key, lib.nameOf(grp->key).c_str(), e.what());
                    }
                }
                byKey[objectKey] = objects.size();
                objects.push_back({objectKey, std::move(o), {}, false});
            } catch (const std::exception& e) {
                scene.objectsFailed++;
                LOG_WARN("object %08X (%s): %s", objectKey, lib.nameOf(objectKey).c_str(), e.what());
            }
        }
    }

    // A child in a hierarchy stores its transform relative to its father (zd_OBJ_CreateHierarchy,
    // 0x62ED80). The composition rule isn't traced; the usual world = father * local fits.
    std::function<const core::Mat4&(size_t)> place = [&](size_t i) -> const core::Mat4& {
        Loaded& l = objects[i];
        if (l.placed) return l.world;
        l.placed = true;  // set first: a cycle ends at the local transform
        l.world = l.object.transform.matrix();
        if (l.object.fatherKey) {
            auto it = byKey.find(l.object.fatherKey);
            if (it != byKey.end() && it->second != i) {
                l.world = place(it->second) * l.world;
                scene.hierarchyChildren++;
            } else {
                scene.fatherlessChildren++;
            }
        }
        return l.world;
    };
    for (size_t i = 0; i < objects.size(); i++) place(i);

    // Control flag 0x10: the object renders from load (0x6322AC sets 0x20 from it; scripts toggle
    // it with OBJ_ControlRenderSet). A child renders only if its father does (0x632D10). Hidden
    // objects are level-design helpers, templates, collision overlays, cinematic props and
    // lights that scripts show. ZD_SHOW_HIDDEN=1 draws them anyway; ZD_HIDE=text[,text...] hides
    // the objects whose name contains one of the texts, and their children (a debugging aid, e.g.
    // to look through a closed door).
    const bool showHidden = std::getenv("ZD_SHOW_HIDDEN") != nullptr;
    std::vector<std::string> hideNames;
    if (const char* h = std::getenv("ZD_HIDE")) {
        std::string list = h;
        for (size_t pos = 0; pos <= list.size();) {
            size_t end = list.find(',', pos);
            if (end == std::string::npos) end = list.size();
            if (end > pos) hideNames.push_back(list.substr(pos, end - pos));
            pos = end + 1;
        }
    }
    std::function<bool(size_t)> rendered = [&](size_t i) -> bool {
        Loaded& l = objects[i];
        if (l.rendered >= 0) return l.rendered != 0;
        l.rendered = (l.object.controlFlags & obj::kControlRenderInit) ? 1 : 0;  // set first: a cycle ends here
        if (!hideNames.empty()) {
            const std::string name = lib.nameOf(l.key);
            for (const std::string& h : hideNames)
                if (name.find(h) != std::string::npos) l.rendered = 0;
        }
        if (l.rendered && l.object.fatherKey) {
            auto it = byKey.find(l.object.fatherKey);
            if (it != byKey.end() && it->second != i && !rendered(it->second)) l.rendered = 0;
        }
        return l.rendered != 0;
    };

    for (size_t li = 0; li < objects.size(); li++) {
        const Loaded& l = objects[li];
        const u32 objectKey = l.key;
        const obj::Object& o = l.object;
        const core::Mat4& world = l.world;
        const core::Vec3 position{world.m[12], world.m[13], world.m[14]};
        positions.push_back(position);
        try {
            if (const res::Ref* rdp = o.component(obj::kComponentRenderParams)) {
                try {
                    auto rbytes = lib.read(rdp->key);
                    if (!rbytes) throw core::LoadError("not in any archive");
                    SceneRenderParams sp;
                    sp.objectKey = objectKey;
                    sp.params = wor::parseRenderParams(res::Resource(std::move(*rbytes)));
                    sp.transform = world;
                    scene.renderParams.push_back(std::move(sp));
                } catch (const std::exception& e) {
                    LOG_WARN("render parameters %08X (%s): %s", rdp->key, lib.nameOf(rdp->key).c_str(), e.what());
                }
            }

            // Sound components are only collected here; snd::SoundWorld reads them.
            if (o.component(19) || o.component(22) || o.component(23)) {
                scene.soundObjects.push_back({objectKey, o.controlFlags, world, o.refs});
            }
            // Collision objects (role 20) likewise, for cob::World: before the render filter, since
            // collision-only objects don't render
            for (const res::Ref* coi : o.components(obj::kComponentCollision)) {
                SceneCollisionObject sc;
                sc.objectKey = objectKey;
                sc.coiKey = coi->key;
                sc.controlFlags = o.controlFlags;
                sc.hasFather = l.object.fatherKey && byKey.count(l.object.fatherKey);
                if (sc.hasFather) {
                    sc.transform = mth::TrMatrix::fromMat4(world);
                } else {
                    const obj::Transform& t = o.transform;
                    std::copy(t.transform, t.transform + 16, sc.transform.m);
                    std::copy(t.rotation, t.rotation + 16, sc.transform.r);
                    sc.transform.t = t.translation;
                    sc.transform.flags = t.flags;
                }
                scene.collisionObjects.push_back(sc);
            }
            // MOTION components (role 68) likewise, for the rays' surface stand-in (motion/world.h)
            for (const res::Ref* mtn : o.components(obj::kComponentMotion))
                scene.motionObjects.push_back({objectKey, mtn->key, world});
            // AI components (role 69) likewise, for the objects the engine's world runs
            if (o.component(obj::kComponentAi)) scene.aiObjects.push_back({objectKey, world});

            if ((!showHidden || !hideNames.empty()) && !rendered(li)) {  // its visuals, particles, flares and lights don't show
                if (!o.components(obj::kComponentVisual).empty() || o.component(obj::kComponentLight)) scene.hiddenObjects++;
                continue;
            }

            // Its sectors (0x63E1E0, after 0x63C700 once the sectors are registered): with its
            // secto mask, from its components' volume, or its position when they give none
            SectorList sectors;
            if (!scene.sectors.empty() || !o.sectoExceptions.empty()) {
                ObjectVolume volume;
                for (const res::Ref& ref : o.refs) {
                    if (!ref.resolvedByLoader()) continue;
                    if (ref.role == obj::kComponentVisual) {
                        auto vi = assets.visualInstance(ref.key);
                        auto mesh = vi && vi->visualKey ? assets.mesh(vi->visualKey) : nullptr;
                        if (!mesh) continue;
                        const RenderMesh::Volume& mv = mesh->render.volume;
                        ObjectVolume v;
                        v.kind = mv.sphere ? ObjectVolume::Kind::Sphere : ObjectVolume::Kind::Box;
                        v.center = mv.center;
                        v.half = mv.sphere ? core::Vec3{mv.radius, mv.radius, mv.radius} : mv.half;
                        volume.add(v);
                    } else if (ref.role == obj::kComponentLight) {
                        if (auto light = assets.light(ref.key)) {
                            const ObjectVolume v = lightVolume(*light);
                            if (v.kind != ObjectVolume::Kind::None) volume.add(v);
                        }
                    }
                }
                const bool infinite = volume.kind == ObjectVolume::Kind::Infinite;
                const bool hasVolume = volume.kind != ObjectVolume::Kind::None && !infinite;
                const WorldBox box = hasVolume ? worldBox(volume, world) : WorldBox{};
                // Control flag 0x800000: the sectors holding the volume's centre (vt+0x10: a
                // sphere's or box's centre moved by the matrix, 0xB66800; a cone's apex plus half
                // its length along the (scaled) Y axis, 0xB787B0)
                const bool byCenter = hasVolume && (o.controlFlags & obj::kControlSectoByCenter);
                core::Vec3 point = position;
                if (byCenter) {
                    point = volume.kind == ObjectVolume::Kind::Cone
                                ? position + core::Vec3{world.m[4], world.m[5], world.m[6]} * (volume.far * 0.5f)
                                : world.transformPoint(volume.center);
                }
                bool outside = false;
                sectors = scene.sectors.objectSectors(o.sectoMask, o.sectoExceptions, hasVolume && !byCenter ? &box : nullptr,
                                                      infinite, point, &outside);
                if (outside) scene.sectorless.push_back({objectKey, hasVolume && !byCenter ? box.center : point, sectors});
                static const char* findText = std::getenv("ZD_FIND");  // how the object was placed
                if (findText && lib.nameOf(objectKey).find(findText) != std::string::npos) {
                    std::string ex, list;
                    for (u16 e : o.sectoExceptions) ex += core::format("%s%+d", ex.empty() ? "" : ",", int(i16(e)));
                    for (u8 i = 0; i < sectors.count; i++) list += core::format("%s%u", i ? "," : "", sectors.sector[i]);
                    const core::Vec3 at = hasVolume && !byCenter ? box.center : point;
                    LOG_INFO("placed %s: control flags %08X, secto mask %02X, exceptions [%s], by %s at %.2f %.2f %.2f "
                             "(half %.2f %.2f %.2f) -> sectors [%s]%s",
                             lib.nameOf(objectKey).c_str(), o.controlFlags, o.sectoMask, ex.c_str(),
                             infinite ? "nothing (infinite)" : hasVolume && !byCenter ? "its volume's box" : byCenter ? "its volume's centre" : "its position",
                             at.x, at.y, at.z, hasVolume && !byCenter ? box.half.x : 0.0f, hasVolume && !byCenter ? box.half.y : 0.0f,
                             hasVolume && !byCenter ? box.half.z : 0.0f, list.empty() ? "0" : list.c_str(), outside ? " (outside every sector)" : "");
                }
            }

            for (const res::Ref* par : o.components(obj::kComponentParticles)) {
                SceneParticles sp;
                sp.objectKey = objectKey;
                sp.parKey = par->key;
                sp.transform = world;
                sp.scripted = o.component(obj::kComponentAi) != nullptr;
                sp.sectors = sectors;
                scene.particles.push_back(sp);
            }

            if (const res::Ref* lns = o.component(obj::kComponentLensFlare)) {
                if (auto flare = assets.lensFlare(lns->key)) {
                    SceneLensFlare sf;
                    sf.objectKey = objectKey;
                    sf.flare = flare;
                    sf.transform = world;
                    sf.position = position;
                    sf.sectors = sectors;
                    scene.lensFlares.push_back(std::move(sf));
                }
            }

            // Every light component (0x63DB30 hands each component the object's state, and each
            // light registers its own item): some objects carry two, such as the Safe House's
            // objective placeholders (a green and a red spot)
            for (const res::Ref* lig : o.components(obj::kComponentLight)) {
                auto light = assets.light(lig->key);
                if (light && !light->live()) scene.bakeOnlyLights++;
                if (light && light->live()) {
                    SceneLight sl;
                    sl.objectKey = objectKey;
                    sl.ligKey = lig->key;
                    sl.light = light;
                    sl.transform = world;
                    sl.position = position;
                    sl.direction = core::normalize({world.m[4], world.m[5], world.m[6]});  // the Y axis
                    sl.sectors = sectors;
                    // The object's event tracks (.eve -> .tre): only a spin is understood
                    if (const res::Ref* eve = o.component(obj::kComponentEvents)) {
                        try {
                            if (auto ebytes = lib.read(eve->key)) {
                                res::Resource eres(std::move(*ebytes));
                                for (const res::Ref& ref : eres.refs()) {
                                    auto tbytes = lib.read(ref.key);
                                    if (!tbytes) continue;
                                    res::Resource tres(std::move(*tbytes));
                                    if (tres.tag() == "TRE_") sl.spin = parseEventSpin(tres);
                                }
                            }
                        } catch (const std::exception& e) {
                            LOG_WARN("event tracks %08X (%s): %s", eve->key, lib.nameOf(eve->key).c_str(), e.what());
                        }
                    }
                    if (light->type == LightType::PointCloud) {
                        if (!scene.probeCloud && light->probeCloud) scene.probeCloud = light;
                    } else {
                        scene.lights.push_back(std::move(sl));
                    }
                }
            }

            // An object can carry several visuals (617 in the game: water surfaces with foam and
            // depth layers, for one); each is drawn.
            const auto visuals = o.components(obj::kComponentVisual);
            if (visuals.empty()) scene.objectsWithoutMesh++;
            for (const res::Ref* visual : visuals) {
                auto vi = assets.visualInstance(visual->key);
                u32 visualKey = vi ? vi->visualKey : 0;
                auto mesh = visualKey ? assets.mesh(visualKey) : nullptr;
                if (!mesh) {
                    scene.objectsWithoutMesh++;
                    continue;
                }
                // Helper geometry: sector boxes (mu8_SpecialObject 30) and meshes with no material
                // at all (collision proxies, spawner shapes). None shows in retail; how the game
                // skips a material-less mesh isn't traced.
                if (o.specialObject == 30 || (!mesh->materialListKey && !vi->materialListKey)) {
                    scene.helperMeshes++;
                    continue;
                }
                // A visual whose modifier isn't rendered at start (its header's mu32_Flags without
                // bit 2: 0x63EBC0 leaves the modifier's render flag 8 clear, and the object's
                // placement, 0x63DB30, then clears its draw bits +0x18 0x1000 / 0x800 for its
                // visual, +0x60): 506 in the game, the barricades' planks, metal shutters, fog
                // volumes and the like that scripts show (MDF_ControlRenderSet, not mirrored), and
                // the Safe House's MC_Home_crossablepart over the shop's counter
                if (!(vi->modifierFlags & 4) && !showHidden) {
                    scene.hiddenObjects++;
                    continue;
                }
                DrawInstance inst;
                inst.objectKey = objectKey;
                inst.viiKey = visual->key;
                if (auto lm = lightmaps.find(visual->key); lm != lightmaps.end()) {
                    inst.lightmapKey = lm->second.textureKey;
                    scene.instancesWithLightmap++;
                }
                inst.meshKey = visualKey;
                inst.zList = vi->zList;
                inst.lightMask = vi->lightMask;
                inst.dynamicState = o.dynamicState;
                inst.drawMask = vi->drawMask;
                inst.viewportVisibility = vi->viewportVisibility;
                inst.instanceFlags = vi->instanceFlags;
                vi->instanceColorRgba(inst.instanceColor);
                std::copy(vi->extra, vi->extra + 3, inst.extraParam);
                inst.transform = world;
                inst.sectors = sectors;
                // The .vii's own material list replaces the mesh's (zd_VIS_LoadCallback 0x7DCEB0).
                // zd_MAT_Load (0x54B2B0) keeps a null in an empty slot; with no material there are
                // no layers to draw the part through (19 of the game's 17,963 groups: gore zones,
                // test tags, a collision mesh).
                auto partMaterials = [&](const Assets::Mesh& m, std::vector<u32>& mtas, std::vector<u8>& none) {
                    const u32 key = vi->materialListKey ? vi->materialListKey : m.materialListKey;
                    auto list = key ? assets.materialList(key) : nullptr;
                    for (const MeshPart& part : m.render.parts) {
                        u32 mta = (list && part.materialId < list->size()) ? (*list)[part.materialId] : 0;
                        mtas.push_back(mta);
                        none.push_back(list && !mta ? 1 : 0);
                    }
                };
                partMaterials(*mesh, inst.partMaterials, inst.partNoMaterial);
                // A LOD set's other levels (0x5379E0), each its own mesh with its own material list
                if (auto lod = assets.lodSet(visualKey)) {
                    if (std::count_if(std::begin(lod->levels), std::end(lod->levels), [](u32 k) { return k != 0; }) > 1) {
                        inst.lod = lod;
                        inst.lodLevels.resize(6);
                        inst.lodLevels[0] = {visualKey, inst.partMaterials, inst.partNoMaterial};
                        for (int i = 1; i < 6; i++) {
                            auto levelMesh = lod->levels[i] ? assets.mesh(lod->levels[i]) : nullptr;
                            if (!levelMesh) continue;  // no level: the pick stops before it
                            DrawInstance::LodLevel& level = inst.lodLevels[i];
                            level.meshKey = lod->levels[i];
                            partMaterials(*levelMesh, level.partMaterials, level.partNoMaterial);
                        }
                    }
                }
                scene.instances.push_back(std::move(inst));
            }
        } catch (const std::exception& e) {
            scene.objectsFailed++;
            LOG_WARN("object %08X (%s): %s", objectKey, lib.nameOf(objectKey).c_str(), e.what());
        }
    }

    // Dynamic objects without a lightmap take spherical harmonics from the probe cloud, sampled
    // at their bounds centre. The visual instance update (0x529FF0) only samples the cloud
    // (0x4D04E0, which also adds USE_SH to the instance) when the visual instance's +0x70 is 3 or
    // more; that byte is the object's mu8_DynamicState (obj+0x4D, copied by 0x63F550). Static
    // objects (state 0, 22,388 of the 26,431 objects with a visual; every water surface) without
    // a lightmap get the ambient term only.
    if (scene.probeCloud) {
        for (DrawInstance& inst : scene.instances) {
            if (inst.lightmapKey || inst.dynamicState < 3) continue;
            auto mesh = assets.mesh(inst.meshKey);
            core::Vec3 c = inst.transform.transformPoint((mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f);
            inst.hasSh = scene.probeCloud->probeCloud->sample(c, inst.sh);
        }
    }

    if (!positions.empty()) {
        auto median = [&](f32 core::Vec3::*axis) {
            std::vector<f32> v;
            for (auto& p : positions) v.push_back(p.*axis);
            std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
            return v[v.size() / 2];
        };
        scene.focus = {median(&core::Vec3::x), median(&core::Vec3::y), median(&core::Vec3::z)};
    }
    return scene;
}

}  // namespace k3d
