// Letting go of the resources of the level states before the current one. A level state loads its
// meshes, materials and textures into the renderer's caches (resources.mm) and, until now, they stayed
// for ever: after the subway door's load the footprint fell 24 MB of 2.3 GB (docs/performance_report.md,
// F6). A resource is made again from the archive when something asks for it, byte for byte, so what a
// state no longer uses can go; the draw lists and the emitters hold the GPU resources by pointer, so the
// sweep goes by what they hold and not by when something was last looked up.
//
// The order of things:
//   1. sweepBegin, when a state's resources start to be prepared (the loader's prewarm, or setScene when
//      nothing prepared them): every cached material, mesh and texture is a candidate, and the Assets'
//      caches start a new generation.
//   2. The prewarm and setScene strike off what the state asks for (sweepKeep*).
//   3. Some frames after the state is set (sweepStep), sweepRun lets go of the candidates that no draw
//      or emitter holds. Textures go with the materials that held them (a texture only the cache holds
//      has a retain count of one). SplashRabbids materials stay: their clock runs from the moment they
//      are made (updateSfx), and making one again would start it over.
#include "Render/Metal/renderer_impl.h"

#include <CoreFoundation/CoreFoundation.h>
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

namespace {

constexpr u32 kSweepAfterFrames = 90;  // 1.5 s of a state: what its first moments draw is in the lists

}  // namespace

void Renderer::Impl::sweepBegin(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets) {
    if (sweepScene == &scene) return;  // (the prewarm began it, setScene follows)
    sweepScene = &scene;
    for (const auto& [key, material] : materials) sweepCandidates.materials.insert(key);
    for (const auto& [key, mesh] : meshes) sweepCandidates.meshes.insert(key);
    for (const auto& [key, mesh] : skinnedMeshes) sweepCandidates.skinnedMeshes.insert(key);
    for (const auto& [key, texture] : textures) sweepCandidates.textures.insert(key);
    assets.beginGeneration();
}

void Renderer::Impl::sweepStep() {
    if (!sweepArmed) return;
    if (++sweepFrames < kSweepAfterFrames) return;
    sweepArmed = false;
    sweepRun();
}

void Renderer::Impl::sweepRun() {
    // What the draws and the emitters hold by pointer
    std::unordered_set<const GpuMaterial*> usedMaterials;
    std::unordered_set<const GpuMesh*> usedMeshes;
    auto note = [&](const DrawItem& d) {
        usedMaterials.insert(d.material);
        usedMeshes.insert(d.mesh);
    };

    auto noteAll = [&](const std::vector<DrawItem>& items) {
        for (const DrawItem& d : items) note(d);
    };

    noteAll(opaque);
    noteAll(mask);
    noteAll(decals);
    noteAll(blend);
    noteAll(skies);
    noteAll(sfxOpaque);
    noteAll(refractionItems);
    noteAll(ldrBloomItems);
    noteAll(postProcessMaskItems);
    noteAll(shadowSolid);
    noteAll(shadowMasked);
    noteAll(smogItems);
    for (const SfxCaster& c : shadowSfx) note(c.item);

    // (the last frame's run-time items, which collectVisualItems makes again every frame)
    noteAll(itemOpaque);
    noteAll(itemMask);
    noteAll(itemBlend);
    noteAll(itemSfxOpaque);
    noteAll(itemDecals);
    noteAll(itemShadowSolid);
    noteAll(itemShadowMasked);
    noteAll(itemPostProcessMask);
    auto noteEmitters = [&](const std::unordered_map<const LyN::Particles::Emitter*, EmitterGpu>& emitters) {
        for (const auto& [emitter, gpu] : emitters) {
            for (const GpuMaterial* m : gpu.layers) usedMaterials.insert(m);
            for (const GpuMaterial* m : gpu.refractionLayers) usedMaterials.insert(m);
            for (const auto& items : gpu.meshItems) noteAll(items);
        }
    };

    noteEmitters(emitterGpu);
    noteEmitters(runtimeEmitterGpu);

    size_t materialsDropped = 0, meshesDropped = 0, skinnedDropped = 0, texturesDropped = 0;
    for (u64 key : sweepCandidates.materials) {
        const auto it = materials.find(key);
        if (it == materials.end() || usedMaterials.count(&it->second) || it->second.sfx) continue;
        materials.erase(it);
        materialsDropped++;
    }

    for (u32 key : sweepCandidates.meshes) {
        const auto it = meshes.find(key);
        if (it == meshes.end() || usedMeshes.count(&it->second)) continue;
        meshes.erase(it);
        meshesDropped++;
    }

    for (u32 key : sweepCandidates.skinnedMeshes) {
        const auto it = skinnedMeshes.find(key);
        if (it == skinnedMeshes.end() || usedMeshes.count(&it->second)) continue;
        skinnedMeshes.erase(it);
        skinnedDropped++;
    }

    for (u32 key : sweepCandidates.textures) {
        const auto it = textures.find(key);
        if (it == textures.end()) continue;

        // Only the cache holds it: no material, light, flare or draw has its id
        if (it->second && CFGetRetainCount((__bridge CFTypeRef)it->second) > 1) continue;
        textures.erase(it);
        texturesDropped++;
    }

    sweepCandidates = {};
    const size_t assetsDropped = assets ? assets->dropUnused() : 0;
    if (Gear::switchGet("ZD_LOAD_PROFILE"))
        LOG_INFO("ZD_LOAD_PROFILE renderer sweep: %zu materials, %zu meshes, %zu skinned meshes, %zu textures and %zu "
                 "cached files let go; %zu materials, %zu meshes, %zu textures left",
                 materialsDropped, meshesDropped, skinnedDropped, texturesDropped, assetsDropped, materials.size(),
                 meshes.size(), textures.size());
}

}  // namespace Host::Render
