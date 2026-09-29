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

u32 Assets::visualOfInstance(u32 viiKey) {
    try {
        auto vii = load(viiKey);
        vii->expectTag("VIS");
        for (const res::Ref& ref : vii->refs()) {
            auto bytes = lib_.read(ref.key);
            if (bytes && bytes->size() >= 0x18 && std::memcmp(bytes->data() + 0x14, "VISU", 4) == 0) return ref.key;
        }
    } catch (const std::exception& e) {
        std::lock_guard<std::mutex> lock(mutex_);
        markFailed(viiKey, "visual instance", e);
    }
    return 0;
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

std::shared_ptr<const TextureData> Assets::texture(u32 texKey) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = textures_.find(texKey); it != textures_.end()) return it->second;
    if (failedBefore(texKey)) return nullptr;
    try {
        TextureDesc desc = parseTex(*load(texKey));
        auto t = std::make_shared<TextureData>(parseTdt(*load(desc.tdtKey)));
        textures_[texKey] = t;
        return t;
    } catch (const std::exception& e) {
        markFailed(texKey, "texture", e);
        return nullptr;
    }
}

Scene buildScene(Assets& assets, const std::vector<u32>& worldKeys) {
    Scene scene;
    std::vector<core::Vec3> positions;
    const big::Library& lib = assets.library();

    for (u32 worldKey : worldKeys) {
        wor::World world;
        try {
            auto bytes = lib.read(worldKey);
            if (!bytes) throw core::LoadError("not in any archive");
            world = wor::parse(worldKey, res::Resource(std::move(*bytes)));
        } catch (const std::exception& e) {
            LOG_ERROR("world %08X: %s", worldKey, e.what());
            continue;
        }
        LOG_INFO("world %08X %s: %zu objects", worldKey, lib.nameOf(worldKey).c_str(), world.objectKeys.size());

        for (u32 objectKey : world.objectKeys) {
            scene.objectCount++;
            try {
                auto bytes = lib.read(objectKey);
                if (!bytes) throw core::LoadError("not in any archive");
                obj::Object o = obj::parse(res::Resource(std::move(*bytes)));
                positions.push_back(o.transform.translation);

                const res::Ref* visual = o.component(obj::kComponentVisual);
                u32 visualKey = visual ? assets.visualOfInstance(visual->key) : 0;
                auto mesh = visualKey ? assets.mesh(visualKey) : nullptr;
                if (!mesh) {
                    scene.objectsWithoutMesh++;
                    continue;
                }
                DrawInstance inst;
                inst.objectKey = objectKey;
                inst.meshKey = visualKey;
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
