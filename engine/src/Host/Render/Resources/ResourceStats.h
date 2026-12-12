#pragma once
#include "Render/Metal/RendererImpl.h"

// The same inventory on both backends. A combined Vulkan depth/stencil allocation counts once.
namespace Host::Render {
template <class State, class TextureSize, class BufferSize>
void collectResourceStats(const State& renderer, Renderer::ResourceStats& stats, TextureSize textureSize,
                          BufferSize bufferSize) {
    auto addTexture = [&](id<MTLTexture> texture) {
        if (!texture) return;

        stats.textureCount++;
        stats.textureBytes += textureSize(texture);
    };

    for (const auto& [key, texture] : renderer.textures) addTexture(texture);
    for (const auto& [key, texture] : renderer.rawTextures) addTexture(texture);
    for (const auto& [key, texture] : renderer.restoredDirts) addTexture(texture);

    auto addMesh = [&](const GpuMesh& mesh) {
        stats.meshCount++;
        for (id<MTLBuffer> buffer : {mesh.vertices, mesh.indices, mesh.blend})
            if (buffer) stats.meshBytes += bufferSize(buffer);
    };

    for (const auto& [key, mesh] : renderer.meshes) addMesh(mesh);
    for (const auto& [key, mesh] : renderer.skinnedMeshes) addMesh(mesh);
    stats.skinnedMeshCount = renderer.skinnedMeshes.size();
    stats.materialCount = renderer.materials.size();

    auto addTarget = [&](const char* name, id<MTLTexture> texture) {
        if (!texture) return;

        stats.targets.push_back({name, textureSize(texture)});
        stats.targetBytes += textureSize(texture);
    };

    addTarget("albedo", renderer.albedoRT);
    addTarget("normal", renderer.normalRT);
    addTarget("precomp", renderer.precompRT);
    addTarget("lightParams", renderer.lightParamsRT);
    addTarget("depth", renderer.depthRT);
    if (renderer.depthRT != renderer.stencilRT) addTarget("stencil", renderer.stencilRT);
    addTarget("hdr", renderer.hdrRT);
    addTarget("copy", renderer.copyRT);
    addTarget("smog", renderer.smogRT);
    addTarget("shaft", renderer.shaftRT);
    addTarget("shaftTemp", renderer.shaftTempRT);
    addTarget("sceneDepth", renderer.sceneDepthRT);
    addTarget("scene", renderer.sceneRT);
    addTarget("aa", renderer.aaRT);
    addTarget("post", renderer.postRT);

    addTarget("half", renderer.halfRT);
    addTarget("dof", renderer.dofRT);
    addTarget("dofTemp", renderer.dofTempRT);
    addTarget("zoomBlur", renderer.zoomBlurRT);
    for (int i = 0; i < int(std::size(renderer.bloomRT)); i++)
        addTarget(("bloom" + std::to_string(i)).c_str(), renderer.bloomRT[i]);
    addTarget("lens", renderer.lensRT);
    addTarget("perturbation", renderer.perturbationRT);
    addTarget("ao", renderer.aoRT);
    addTarget("aoPos", renderer.aoPosRT);
    addTarget("aoTemp", renderer.aoTempRT);
    addTarget("aoResult", renderer.aoResultRT);
    addTarget("viewport", renderer.viewportTarget);
    addTarget("gamma", renderer.gammaTarget);
    addTarget("tvViewCopy", renderer.tvViewCopy);
    addTarget("shadowMaps", renderer.shadowMaps);
}
}  // namespace Host::Render
