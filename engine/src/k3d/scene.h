#pragma once

#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "big/archive.h"
#include "core/math.h"
#include "k3d/lightmap.h"
#include "k3d/material.h"
#include "k3d/texture.h"
#include "k3d/visual.h"

namespace k3d {

// Loads parsed assets by key and caches them, like the engine's key-based loader.
// A key that fails to load is remembered, logged once, and returns nullptr afterwards.
class Assets {
public:
    explicit Assets(const big::Library& library) : lib_(library) {}

    const big::Library& library() const { return lib_; }

    struct Mesh {
        RenderMesh render;
        u32 materialListKey = 0;  // the .mat this mesh references
    };

    std::shared_ptr<const Mesh> mesh(u32 visualKey);  // follows .lod to its first level
    std::shared_ptr<const std::vector<u32>> materialList(u32 key);
    std::shared_ptr<const Material> material(u32 key);
    struct Texture {
        TextureDesc desc;
        TextureData data;
    };
    std::shared_ptr<const Texture> texture(u32 texKey);  // .tex + its .tdt pixels

    // Visual instance (.vii) -> the visual (.geo/.lod) it draws.
    u32 visualOfInstance(u32 viiKey);

private:
    std::optional<res::Resource> load(u32 key);
    bool failedBefore(u32 key);
    void markFailed(u32 key, const char* what, const std::exception& e);

    const big::Library& lib_;
    std::mutex mutex_;
    std::unordered_map<u32, std::shared_ptr<const Mesh>> meshes_;
    std::unordered_map<u32, std::shared_ptr<const std::vector<u32>>> materialLists_;
    std::unordered_map<u32, std::shared_ptr<const Material>> materials_;
    std::unordered_map<u32, std::shared_ptr<const Texture>> textures_;
    std::unordered_set<u32> failed_;
};

struct DrawInstance {
    u32 objectKey = 0;
    u32 viiKey = 0;        // visual instance
    u32 lightmapKey = 0;   // lightmap .tex from the world's .lml, 0 if none
    u32 meshKey = 0;
    core::Mat4 transform;
    std::vector<u32> partMaterials;  // .mta key per mesh part (0 = none)
};

struct Scene {
    std::vector<DrawInstance> instances;
    core::Vec3 focus;  // median object position, a good place to start the camera
    size_t objectCount = 0;
    size_t objectsWithoutMesh = 0;
    size_t objectsFailed = 0;
    size_t lightmapLists = 0;
    size_t instancesWithLightmap = 0;
};

Scene buildScene(Assets& assets, const std::vector<u32>& worldKeys);

}  // namespace k3d
