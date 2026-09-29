#include "k3d/scene.h"

#include <algorithm>
#include <cstring>

#include "core/log.h"
#include "obj/object.h"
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
            if (visual.lodKeys.empty()) throw core::LoadError("LOD set without levels");
            key = visual.lodKeys[0];
            resource = load(key);
            visual = parseVisual(*resource);
            if (visual.type != VisualType::Mesh) throw core::LoadError("LOD level isn't a mesh");
        }
        auto m = std::make_shared<Mesh>();
        m->render = buildRenderMesh(visual.mesh);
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

}  // namespace

Scene buildScene(Assets& assets, const std::vector<u32>& worldKeys) {
    Scene scene;
    std::vector<core::Vec3> positions;
    const big::Library& lib = assets.library();

    // Lightmap lists first: the lighting layer can come after the geometry layer.
    LightmapList lightmaps;
    std::vector<wor::World> worlds;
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

    for (const wor::World& world : worlds) {
        LOG_INFO("world %08X %s: %zu objects", world.key, lib.nameOf(world.key).c_str(), world.objectKeys.size());

        for (u32 objectKey : world.objectKeys) {
            scene.objectCount++;
            try {
                auto bytes = lib.read(objectKey);
                if (!bytes) throw core::LoadError("not in any archive");
                obj::Object o = obj::parse(res::Resource(std::move(*bytes)));
                positions.push_back(o.transform.translation);

                if (const res::Ref* rdp = o.component(obj::kComponentRenderParams)) {
                    try {
                        auto rbytes = lib.read(rdp->key);
                        if (!rbytes) throw core::LoadError("not in any archive");
                        SceneRenderParams sp;
                        sp.objectKey = objectKey;
                        sp.params = wor::parseRenderParams(res::Resource(std::move(*rbytes)));
                        sp.transform = o.transform.matrix();
                        scene.renderParams.push_back(std::move(sp));
                    } catch (const std::exception& e) {
                        LOG_WARN("render parameters %08X (%s): %s", rdp->key, lib.nameOf(rdp->key).c_str(), e.what());
                    }
                }

                if (const res::Ref* lns = o.component(obj::kComponentLensFlare)) {
                    if (auto flare = assets.lensFlare(lns->key)) {
                        SceneLensFlare sf;
                        sf.objectKey = objectKey;
                        sf.flare = flare;
                        sf.transform = o.transform.matrix();
                        sf.position = o.transform.translation;
                        scene.lensFlares.push_back(std::move(sf));
                    }
                }

                if (const res::Ref* lig = o.component(obj::kComponentLight)) {
                    auto light = assets.light(lig->key);
                    if (light && !light->live()) scene.bakeOnlyLights++;
                    if (light && light->live()) {
                        SceneLight sl;
                        sl.objectKey = objectKey;
                        sl.ligKey = lig->key;
                        sl.light = light;
                        sl.transform = o.transform.matrix();
                        sl.position = o.transform.translation;
                        const f32* y = o.transform.transform + 4;  // row 1: the Y axis
                        sl.direction = core::normalize({y[0], y[1], y[2]});
                        if (light->type == LightType::PointCloud) {
                            if (!scene.probeCloud && light->probeCloud) scene.probeCloud = light;
                        } else {
                            scene.lights.push_back(std::move(sl));
                        }
                    }
                }

                const res::Ref* visual = o.component(obj::kComponentVisual);
                auto vi = visual ? assets.visualInstance(visual->key) : nullptr;
                u32 visualKey = vi ? vi->visualKey : 0;
                auto mesh = visualKey ? assets.mesh(visualKey) : nullptr;
                if (!mesh) {
                    scene.objectsWithoutMesh++;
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
                vi->instanceColorRgba(inst.instanceColor);
                std::copy(vi->extra, vi->extra + 3, inst.extraParam);
                inst.transform = o.transform.matrix();
                auto list = mesh->materialListKey ? assets.materialList(mesh->materialListKey) : nullptr;
                for (const MeshPart& part : mesh->render.parts) {
                    u32 mta = (list && part.materialId < list->size()) ? (*list)[part.materialId] : 0;
                    inst.partMaterials.push_back(mta);
                }
                scene.instances.push_back(std::move(inst));
            } catch (const std::exception& e) {
                scene.objectsFailed++;
                LOG_WARN("object %08X (%s): %s", objectKey, lib.nameOf(objectKey).c_str(), e.what());
            }
        }
    }

    // Objects without a lightmap take spherical harmonics from the probe cloud, sampled
    // at their bounds centre.
    if (scene.probeCloud) {
        for (DrawInstance& inst : scene.instances) {
            if (inst.lightmapKey) continue;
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
