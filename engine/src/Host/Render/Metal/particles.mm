// Particle quads and mesh particles.
#include "Render/Metal/renderer_impl.h"

#include <algorithm>
#include <unordered_map>

namespace Host::Render {

void Renderer::Impl::drawParticles(id<MTLRenderCommandEncoder> enc, const ParticleDraw& p, id<MTLBuffer> vertices,
                                   FrameStats& stats) {
    EncoderState& state = EncoderState::of(enc);
    state.cullMode(MTLCullModeNone);
    state.vertexBuffer(vertices, 0, 0);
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

bool Renderer::Impl::particleItemSeen(const LyN::Particles::ParticleSystem& system,
                                      const LyN::K3D::SectorList& sectors) const {
    // The item's viewport bits are the item's default (kItemViewports: [I] no particle file sets them), against
    // the view's masks (0x47D820); its bounding volume is its volume object (+0x60: a box, as made a point at the
    // origin until the preparation hands it the item's box, Particles/ParticleVolume.h) through its matrix (+0x20, the
    // object's), tested as every box volume is (the sector's volume plane by plane, the oriented box's reach, the far
    // distance: 0xB70D30)
    if (!viewSees(kItemViewports)) return false;

    return sectorView.acceptsOrientedVolume(sectors, system.matrix, system.volume.center, system.volume.half);
}

// The particle systems' quads for this frame, and a draw per batch and material layer.
id<MTLBuffer> Renderer::Impl::buildParticles(const Camera& cam, std::vector<LyN::Particles::ParticleVertex>& vertices,
                                             std::vector<LyN::Particles::ParticleBatch>& batches,
                                             std::vector<ParticleDraw>& draws,
                                             std::vector<ParticleDraw>& refractionDraws) {
    if (!particleWorld && runtimeParticles.empty()) return nil;
    const Gear::Vec3 forward = cam.forward(), right = cam.right();
    const Gear::Vec3 up = Gear::cross(right, forward);
    if (particleWorld) particleWorld->build(cam.position, right, up, forward, vertices, batches);

    // The run-time objects' systems after the scene's (the effects the gamecode duplicated)
    std::vector<const LyN::Particles::ParticleSystem*> runtime;
    for (const LyN::Particles::ParticleItem& item : runtimeParticles) runtime.push_back(item.system);
    LyN::Particles::quadsBuild(runtime, cam.position, right, up, forward, vertices, batches);
    if (vertices.empty()) return nil;
    u32 maxQuads = 0;
    for (const LyN::Particles::ParticleBatch& b : batches) {
        maxQuads = std::max(maxQuads, b.vertexCount / 4);
        const EmitterGpu* g = emitterGpuFind(b.emitter);
        if (!g) continue;

        // The system's item, in its object's sectors (0x4DCC80), collected by the view's traversal (0x47D820)
        if (!particleItemSeen(*b.system, g->sectors)) continue;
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

        quadIndices = [device newBufferWithBytes:idx.data()
                                          length:idx.size() * sizeof(u32)
                                         options:MTLResourceStorageModeShared];
    }

    return frameBuffers.take(device, shFrameStamp, vertices.data(),
                             vertices.size() * sizeof(LyN::Particles::ParticleVertex));
}

// A mesh particle emitter's draws, per mesh: its parts with the materials of the mesh's own
// .mat, at the origin (placed per particle each frame).
void Renderer::Impl::setupMeshParticles(EmitterGpu& g, const LyN::Particles::Emitter& e, LyN::K3D::Assets& assets) {
    for (u32 key : e.def->meshes) {
        std::vector<DrawItem>& items = g.meshItems.emplace_back();
        auto mesh = key ? assets.mesh(key) : nullptr;
        if (!mesh || mesh->render.vertices.empty()) continue;
        const GpuMesh& gm = uploadMesh(key, *mesh);
        DrawUniforms du = g.uniforms;
        du.features2[0] = mesh->render.hasColor ? 1 : 0;  // USE_RLI1
        auto list = mesh->materialListKey ? assets.materialList(mesh->materialListKey) : nullptr;
        const Gear::Vec3 center = (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
        const f32 radius = Gear::length(mesh->render.boundsMax - mesh->render.boundsMin) * 0.5f;

        for (size_t p = 0; p < gm.parts.size(); p++) {
            // 0x4EAAA0: past the list's end its last entry (0xFFFF, the default material: [I] not drawn)
            const u32 id = gm.parts[p].materialId;
            const u32 mta =
                (list && !list->empty() && id != 0xFFFF) ? (*list)[std::min<size_t>(id, list->size() - 1)] : 0;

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
void Renderer::Impl::buildMeshParticles(std::vector<DrawItem>& opaqueOut, std::vector<DrawItem>& maskOut,
                                        std::vector<DrawItem>& blendOut, std::vector<DrawItem>& sfxOpaqueOut,
                                        std::vector<DrawItem>* refractionOut) {
    if ((!particleWorld && runtimeParticles.empty()) || debug.noParticles) return;
    std::vector<LyN::Particles::MeshParticle> list;
    if (particleWorld) particleWorld->buildMeshes(list);
    std::vector<const LyN::Particles::ParticleSystem*> runtime;
    for (const LyN::Particles::ParticleItem& item : runtimeParticles) runtime.push_back(item.system);
    LyN::Particles::meshesBuild(runtime, list);
    std::unordered_map<const LyN::Particles::ParticleSystem*, bool> itemSeen;

    for (const LyN::Particles::MeshParticle& m : list) {
        const EmitterGpu* gpu = emitterGpuFind(m.emitter);
        if (!gpu || m.mesh >= gpu->meshItems.size()) continue;
        f32 scale = 0;
        for (int c = 0; c < 3; c++)
            scale = std::max(scale, Gear::length({m.transform.at(0, c), m.transform.at(1, c), m.transform.at(2, c)}));
        for (const DrawItem& t : gpu->meshItems[m.mesh]) {
            DrawItem d = t;
            d.stencil = gpu->stencil;
            copyMatrix(m.transform, d.uniforms.model);
            for (int c = 0; c < 4; c++) d.uniforms.instanceColor[c] = f32((m.color >> (8 * c)) & 0xFF) / 255.0f;
            d.center = m.transform.transformPoint(t.center);
            d.radius = t.radius * scale;
            d.system = m.system;  // its emitter's mesh item, a child of the system's
            d.emitterIndex = u32(m.emitter - m.system->emitters.data());
            d.meshItem = m.mesh + 1;

            // The mesh items are children of the system's item, which the lists add with it (0x4A93C0): they are
            // collected when the system's item is, whatever their particles' own bounds
            auto seen = itemSeen.find(m.system);
            if (seen == itemSeen.end())
                seen = itemSeen.emplace(m.system, particleItemSeen(*m.system, gpu->sectors)).first;
            if (!seen->second) continue;
            if (d.material->refraction) {
                if (refractionOut) refractionOut->push_back(d);
                continue;
            }

            if (d.material->sfx) {
                (d.material->sfx->p.blendMode == 0 ? sfxOpaqueOut : blendOut).push_back(d);
                continue;
            }

            switch (d.material->alpha) {
                case LyN::K3D::AlphaMode::Opaque:
                    opaqueOut.push_back(d);
                    break;
                case LyN::K3D::AlphaMode::Mask:
                    maskOut.push_back(d);
                    break;
                case LyN::K3D::AlphaMode::Blend:
                    blendOut.push_back(d);
                    break;  // forward lights: encodeForward
            }
        }
    }
}

}  // namespace Host::Render
