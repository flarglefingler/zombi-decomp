// Particle quads and mesh particles.
#include "render/metal/renderer_impl.h"

#include <algorithm>

namespace render {

void Renderer::Impl::drawParticles(id<MTLRenderCommandEncoder> enc, const ParticleDraw& p, id<MTLBuffer> vertices, FrameStats& stats) {
    [enc setCullMode:MTLCullModeNone];
    [enc setVertexBuffer:vertices offset:0 atIndex:0];
    [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                    indexCount:p.batch->vertexCount / 4 * 6
                     indexType:MTLIndexTypeUInt32
                   indexBuffer:quadIndices
             indexBufferOffset:0
                 instanceCount:1
                    baseVertex:p.batch->firstVertex
                  baseInstance:0];
    stats.drawCalls++;
}

// The particle systems' quads for this frame, and a draw per batch and material layer.
id<MTLBuffer> Renderer::Impl::buildParticles(const Camera& cam, std::vector<vfx::ParticleVertex>& vertices,
                                             std::vector<vfx::ParticleBatch>& batches, std::vector<ParticleDraw>& draws,
                                             std::vector<ParticleDraw>& refractionDraws) {
    if (!particleWorld && runtimeParticles.empty()) return nil;
    const core::Vec3 forward = cam.forward(), right = cam.right();
    const core::Vec3 up = core::cross(right, forward);
    if (particleWorld) particleWorld->build(cam.position, right, up, forward, vertices, batches);
    // The run-time objects' systems after the scene's (the effects the gamecode duplicated)
    std::vector<const vfx::ParticleSystem*> runtime;
    for (const vfx::ParticleItem& item : runtimeParticles) runtime.push_back(item.system);
    vfx::quadsBuild(runtime, cam.position, right, up, forward, vertices, batches);
    if (vertices.empty()) return nil;
    u32 maxQuads = 0;
    for (const vfx::ParticleBatch& b : batches) {
        maxQuads = std::max(maxQuads, b.vertexCount / 4);
        const EmitterGpu* g = emitterGpuFind(b.emitter);
        if (!g) continue;
        // An item of its object's sectors (0x4DCC80); its volume isn't traced: the batch's
        // centre and the emitter's radius are tested. Its viewport bits are the item's default
        // (kItemViewports: [I] no particle file sets them), against the view's masks (0x47D820)
        if (!viewSees(kItemViewports)) continue;
        if (!sectorView.accepts(g->sectors, b.center, g->radius)) continue;
        for (const GpuMaterial* m : g->layers) draws.push_back({&b, m, g});
        for (const GpuMaterial* m : g->refractionLayers) refractionDraws.push_back({&b, m, g});
    }
    if (maxQuads > quadIndexCapacity) {
        quadIndexCapacity = std::max(maxQuads, 1024u);
        std::vector<u32> idx(size_t(quadIndexCapacity) * 6);
        for (u32 q = 0; q < quadIndexCapacity; q++) {
            const u32 base[6] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < 6; k++) idx[q * 6 + k] = q * 4 + base[k];
        }
        quadIndices = [device newBufferWithBytes:idx.data() length:idx.size() * sizeof(u32) options:MTLResourceStorageModeShared];
    }
    return [device newBufferWithBytes:vertices.data()
                               length:vertices.size() * sizeof(vfx::ParticleVertex)
                              options:MTLResourceStorageModeShared];
}

// A mesh particle emitter's draws, per mesh: its parts with the materials of the mesh's own
// .mat, at the origin (placed per particle each frame).
void Renderer::Impl::setupMeshParticles(EmitterGpu& g, const vfx::Emitter& e, k3d::Assets& assets) {
    for (u32 key : e.def->meshes) {
        std::vector<DrawItem>& items = g.meshItems.emplace_back();
        auto mesh = key ? assets.mesh(key) : nullptr;
        if (!mesh || mesh->render.vertices.empty()) continue;
        const GpuMesh& gm = uploadMesh(key, *mesh);
        DrawUniforms du = g.uniforms;
        du.features2[0] = mesh->render.hasColor ? 1 : 0;  // USE_RLI1
        auto list = mesh->materialListKey ? assets.materialList(mesh->materialListKey) : nullptr;
        const core::Vec3 center = (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
        const f32 radius = core::length(mesh->render.boundsMax - mesh->render.boundsMin) * 0.5f;
        for (size_t p = 0; p < gm.parts.size(); p++) {
            // 0x4EAAA0: past the list's end its last entry (0xFFFF, the default material: [I] not drawn)
            const u32 id = gm.parts[p].materialId;
            const u32 mta = (list && !list->empty() && id != 0xFFFF) ? (*list)[std::min<size_t>(id, list->size() - 1)] : 0;
            for (int layer : drawnLayers(mta, assets)) {
                const GpuMaterial* mat = gpuMaterial(mta, layer, assets);
                if (mat->decal || mat->sky) continue;
                items.push_back(DrawItem{&gm, &gm.parts[p], mat, white, du, center, radius, 0, mta, layer});
            }
            for (const GpuMaterial* mat : refractionLayers(mta, assets))
                items.push_back(DrawItem{&gm, &gm.parts[p], mat, white, du, center, radius, 0, mta, 0});
        }
    }
}

// This frame's mesh particles as draws, sorted into the passes like scene draws.
void Renderer::Impl::buildMeshParticles(std::vector<DrawItem>& opaqueOut, std::vector<DrawItem>& maskOut, std::vector<DrawItem>& blendOut,
                                        std::vector<DrawItem>& sfxOpaqueOut, std::vector<DrawItem>* refractionOut) {
    if ((!particleWorld && runtimeParticles.empty()) || debug.noParticles) return;
    std::vector<vfx::MeshParticle> list;
    if (particleWorld) particleWorld->buildMeshes(list);
    std::vector<const vfx::ParticleSystem*> runtime;
    for (const vfx::ParticleItem& item : runtimeParticles) runtime.push_back(item.system);
    vfx::meshesBuild(runtime, list);
    for (const vfx::MeshParticle& m : list) {
        const EmitterGpu* gpu = emitterGpuFind(m.emitter);
        if (!gpu || m.mesh >= gpu->meshItems.size()) continue;
        f32 scale = 0;
        for (int c = 0; c < 3; c++)
            scale = std::max(scale, core::length({m.transform.at(0, c), m.transform.at(1, c), m.transform.at(2, c)}));
        for (const DrawItem& t : gpu->meshItems[m.mesh]) {
            DrawItem d = t;
            d.stencil = gpu->stencil;
            copyMatrix(m.transform, d.uniforms.model);
            for (int c = 0; c < 4; c++) d.uniforms.instanceColor[c] = f32((m.color >> (8 * c)) & 0xFF) / 255.0f;
            d.center = m.transform.transformPoint(t.center);
            d.radius = t.radius * scale;
            d.system = m.system;  // the system's item draws its elements together
            d.emitterIndex = u32(m.emitter - m.system->emitters.data());
            if (!viewSees(kItemViewports)) continue;  // the system's item (0x47D820), as above
            if (!sectorView.accepts(gpu->sectors, d.center, d.radius)) continue;
            if (d.material->refraction) {
                if (refractionOut) refractionOut->push_back(d);
                continue;
            }
            if (d.material->sfx) {
                (d.material->sfx->p.blendMode == 0 ? sfxOpaqueOut : blendOut).push_back(d);
                continue;
            }
            switch (d.material->alpha) {
                case k3d::AlphaMode::Opaque: opaqueOut.push_back(d); break;
                case k3d::AlphaMode::Mask: maskOut.push_back(d); break;
                case k3d::AlphaMode::Blend: blendOut.push_back(d); break;  // forward lights: encodeForward
            }
        }
    }
}

}  // namespace render
