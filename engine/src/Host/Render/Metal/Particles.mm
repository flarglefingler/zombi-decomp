// The effects the renderer draws from vertex data it rebuilds every frame: the particle systems' quads and mesh
// particles, the XMen trail's strips, the line effects (EffectModifier) and the K3D_SpritePack GPU sprites. Each
// builder collects the visible items of the frame, fills a vertex (or sprite) buffer from the frame's buffer pool
// and returns the draws the passes then encode (the draw order and the pipelines are the passes', not decided here).
//   drawParticles, buildParticles       particle quads, a draw per batch and material layer
//   setupMeshParticles, buildMeshParticles   mesh particles as ordinary draws, sorted into the scene's passes
//   buildTrails (ZOMBI.exe 0x543F40 / 0x53B300 / 0x543C50)   the XMen trail's dynamic strips
//   buildEffects (0x4DAEA0)             line effects: two triangles per effect
//   gpuSpriteConstants, buildGpuSprites K3D_SpritePack's visual (0x548A90 -> 0x548960) with its GPUSprite material
// Was: particles.mm, trails.mm, gpu_sprites.mm.
// Specs: docs/formats/gpu_sprite.md, docs/formats/vfx.md; shaders/material/GPUSprite.metal (the sprite constants).
#include "Render/Metal/RendererImpl.h"

#include <algorithm>
#include <bit>
#include <unordered_map>
#include <unordered_set>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "K3D/EffectModifier.h"
#include "K3D/Material.h"
#include "K3D/Visibility.h"

namespace Host::Render {

namespace {

// A particle quad: four vertices drawn as two triangles (six indices)
constexpr int kVerticesPerQuad = 4;
constexpr int kIndicesPerQuad = 6;
constexpr u32 kMinQuadIndexCapacity = 1024;  // [I] the index buffer's smallest size, in quads

// A colour is four bytes, red in the lowest
constexpr int kColorComponents = 4;
constexpr int kBitsPerChannel = 8;
constexpr u32 kChannelMask = 0xFF;
constexpr f32 kChannelMax = 255.0f;
constexpr int kGreenShift = 8;
constexpr int kBlueShift = 16;
constexpr int kAlphaShift = 24;

// A part's .mat entry of 0xFFFF is the default material (0x4EAAA0)
constexpr u16 kDefaultMaterialId = 0xFFFF;

// The trail (0x53B300): four pairs of vertices for each history sample
constexpr int kTrailPairsPerSample = 4;
constexpr f32 kTrailSectorRadius = 3.0f;  // [I] the radius the trail's sector test takes around its newest point

// A line effect is two triangles of four corners (0x4DAEA0: indices 0,1,2,2,3,0)
constexpr u32 kLineEffectVertexCount = 6;

// The sectors' layer mask of a pack's box: all layers
constexpr u8 kAllSectorLayers = 0xFF;

// The extrusion modes of a GPUSprite layer (+0x88; 0 and above 7 are CONST_AXIS)
constexpr u32 kExtrusionConstAxis = 0;
constexpr u32 kExtrusionPlanarZ = 1;
constexpr u32 kExtrusionPlanar = 2;
constexpr u32 kExtrusionStanding = 3;
constexpr u32 kExtrusionHanging = 4;
constexpr u32 kExtrusionStandingTilted = 5;  // [I] named by its axis, the camera's up tilted towards +z (0x4FC9B0)
constexpr u32 kExtrusionHangingTilted = 6;  // [I] the same axis, hanging
constexpr u32 kExtrusionNone = 7;  // the mesh path

// A GPUSprite layer's blend 0..3 picks the blend states 0x25..0x28 (+0x5C), anything else none
constexpr u32 kLastGpuSpriteBlend = 3;

// The feature bits of shaders/material/GPUSprite.metal
constexpr u32 kGsDepthTransparency = 1u << 0;
constexpr u32 kGsTexAnim = 1u << 1;
constexpr u32 kGsTexAnimClamp = 1u << 2;
constexpr u32 kGsSubSprite = 1u << 3;
constexpr u32 kGsRotation = 1u << 4;
constexpr u32 kGsRotationMod = 1u << 5;
constexpr u32 kGsFog = 1u << 6;
constexpr u32 kGsFogToBlack = 1u << 7;
constexpr u32 kGsSmog = 1u << 8;

// The cosine and sine series of 2 pi a, a in [-0.5, 0.5] (+0x140, +0x150): the original's constants, as bit patterns
constexpr f32 kCosSeries0 = std::bit_cast<f32>(0x3F800000u);
constexpr f32 kCosSeries1 = std::bit_cast<f32>(0xC19AB6AFu);
constexpr f32 kCosSeries2 = std::bit_cast<f32>(0x4283E0F9u);
constexpr f32 kCosSeries3 = std::bit_cast<f32>(0xC2A4A9E2u);
constexpr f32 kSinSeries0 = std::bit_cast<f32>(0x40CBF12Cu);
constexpr f32 kSinSeries1 = std::bit_cast<f32>(0xC2255DE7u);
constexpr f32 kSinSeries2 = std::bit_cast<f32>(0x42A52625u);
constexpr f32 kSinSeries3 = std::bit_cast<f32>(0xC299696Cu);

// 0.9999, the scale that keeps a texture animation's last tile inside its cell (DAT_00D250B8)
constexpr f32 kTileEdgeScale = std::bit_cast<f32>(0x3F7FF972u);

void setFloat4(f32 out[4], f32 x, f32 y, f32 z, f32 w) {
    out[0] = x;
    out[1] = y;
    out[2] = z;
    out[3] = w;
}

// The constants 0x4FB890 sets for a GPUSprite layer (VS_MatConst c17 from +0xD0, PS_MatConst c5)
// and its defines, with 0x4FC9B0's extrusion axes from the device's inverse view (+0x120: its first
// row the camera's right, its second its up: the view 0x4772B0 pushes is the render camera's with
// its second row, the camera's down, negated). False when the layer's sprites aren't drawn here.
bool gpuSpriteConstants(const LyN::K3D::MaterialLayer::GpuSprite& sprite, Gear::Vec3 right, Gear::Vec3 up, bool viewFog,
                        GpuSpriteUniforms& uniforms) {
    namespace F = LyN::K3D::GpuSpriteFlags;
    uniforms = {};  // memset(+0xD0, 0, 0xC0)

    // +0xD0: the clock +0xD4 only the no-extrusion path reads
    setFloat4(uniforms.fades, 1.0f / sprite.nearFade, 0.0f, sprite.animSpeed, 0.0f);

    // 0x4FBAF5: the extrusion mode (+0x88) -> USE_EXTRUSION_BIT0/1 and f4_ExtCoefOp
    setFloat4(uniforms.extCoefOp, 1.0f, 1.0f, 0.0f, 0.0f);  // +0x120
    u32 extrusionBits = 1;
    switch (sprite.extrusion) {
        case kExtrusionPlanarZ:
            extrusionBits = 2;
            break;
        case kExtrusionPlanar:
            extrusionBits = 3;
            break;
        case kExtrusionStanding:
        case kExtrusionStandingTilted:
            setFloat4(uniforms.extCoefOp, 1.0f, 1.0f, 0.0f, 1.0f);
            break;
        case kExtrusionHanging:
        case kExtrusionHangingTilted:
            setFloat4(uniforms.extCoefOp, 1.0f, 1.0f, 0.0f, -1.0f);
            break;
        case kExtrusionNone:
            extrusionBits = 0;
            break;
        default:
            break;  // 0 and above 7: CONST_AXIS
    }

    if (extrusionBits == 0) return false;  // [the no-extrusion path isn't ported: no shipped pack layer uses it]
    uniforms.features[1] = extrusionBits;

    // 0x4FC9B0: the axes by the mode (others keep the zeros)
    Gear::Vec3 axis1{};
    Gear::Vec3 axis2{};
    switch (sprite.extrusion) {
        case kExtrusionConstAxis:
            axis1 = right;
            axis2 = up;
            break;
        case kExtrusionStanding:
        case kExtrusionHanging:
            axis1 = right;
            axis2 = {0, 0, 1};
            break;
        case kExtrusionStandingTilted:
        case kExtrusionHangingTilted: {
            axis1 = right;
            const Gear::Vec3 tilted{up.x, up.y, up.z + 1.0f};
            // 0x498C00: zero stays zero
            const f32 tiltedLength = std::sqrt(tilted.x * tilted.x + tilted.y * tilted.y + tilted.z * tilted.z);
            axis2 = tiltedLength != 0.0f ? tilted * (1.0f / tiltedLength) : Gear::Vec3{};

            break;
        }
        default:
            break;
    }

    setFloat4(uniforms.extrusionDir1Anim, axis1.x, axis1.y, axis1.z, 0.0f);
    setFloat4(uniforms.extrusionDir2, axis2.x, axis2.y, axis2.z, 0.0f);
    setFloat4(uniforms.subSprScale, 0.0f, 0.0f, sprite.spriteScale[0], sprite.spriteScale[1]);  // +0x110
    setFloat4(uniforms.scaleSpeed, sprite.scaleSpeed[0], sprite.scaleSpeed[1], 0.0f, 0.0f);  // +0x170

    // The cosine and sine series of 2 pi a, a in [-0.5, 0.5] (+0x140, +0x150)
    setFloat4(uniforms.cosSeries, kCosSeries0, kCosSeries1, kCosSeries2, kCosSeries3);
    setFloat4(uniforms.sinSeries, kSinSeries0, kSinSeries1, kSinSeries2, kSinSeries3);
    setFloat4(uniforms.accelPosRot, sprite.acceleration[0], sprite.acceleration[1], sprite.acceleration[2],
              sprite.rotationSpeed);  // +0x100

    // f4_FadeInOut (+0x180): in over fadeIn, out over fadeOut, of the normalised time; none when 0
    if (sprite.fadeIn == 0.0f) {
        uniforms.fadeInOut[0] = 0.0f;
        uniforms.fadeInOut[2] = 1.0f;
    } else {
        uniforms.fadeInOut[0] = 1.0f / sprite.fadeIn;
        uniforms.fadeInOut[2] = 0.0f;
    }

    if (sprite.fadeOut == 0.0f) {
        uniforms.fadeInOut[1] = 0.0f;
        uniforms.fadeInOut[3] = 1.0f;
    } else {
        uniforms.fadeInOut[1] = -1.0f / sprite.fadeOut;
        uniforms.fadeInOut[3] = -uniforms.fadeInOut[1];
    }

    u32 featureBits = 0;

    if (sprite.flags & F::kTexAnim) {
        const u32 columns = sprite.animTiles[0];
        const u32 rows = sprite.animTiles[1];
        uniforms.extrusionDir1Anim[3] = 1.0f / f32(i32(columns * rows));  // +0xEC
        uniforms.animConst[0] = f32(i32(columns)) * kTileEdgeScale;
        uniforms.animConst[1] = f32(i32(rows)) * kTileEdgeScale;
        featureBits |= kGsTexAnim;
        if (sprite.flags & F::kSubSprite) {
            uniforms.animConst[2] = 1.0f / f32(i32(columns * sprite.subSprites[0]));
            uniforms.animConst[3] = 1.0f / f32(i32(rows * sprite.subSprites[1]));
            uniforms.subSprScale[0] = f32(i32(sprite.subSprites[0]));
            uniforms.subSprScale[1] = f32(i32(sprite.subSprites[1]));
            featureBits |= kGsSubSprite;
        } else {
            uniforms.animConst[2] = 1.0f / f32(i32(columns));
            uniforms.animConst[3] = 1.0f / f32(i32(rows));
        }

        if (sprite.flags & F::kTexAnimClamp) featureBits |= kGsTexAnimClamp;
    } else if (sprite.flags & F::kSubSprite) {
        uniforms.subSprScale[0] = 1.0f / f32(i32(sprite.subSprites[0]));
        uniforms.subSprScale[1] = 1.0f / f32(i32(sprite.subSprites[1]));
        featureBits |= kGsSubSprite;
    }

    if (sprite.flags & F::kDepthTransparency) featureBits |= kGsDepthTransparency;
    if (sprite.flags & F::kRotation) featureBits |= kGsRotation;
    if (sprite.flags & F::kRotationMod) featureBits |= kGsRotationMod;

    // USE_FOG kept in the pixel shader's mask with flag 2 (0x4FB94D), on while the view has fog
    // (0x4C96C0); the additive blend states fog to black (0x5AFA10)
    if ((sprite.flags & F::kFog) && viewFog) featureBits |= kGsFog;

    // USE_SMOG kept with flag 1 (0x4FB923), while the smog buffer exists (0x4C96C0: the shader reads
    // FrameUniforms.smog.z)
    if (sprite.flags & F::kSmog) featureBits |= kGsSmog;

    // the fog (and smog) colour of the additive blend states is black (the same register, 0x5AFA10)
    if ((featureBits & (kGsFog | kGsSmog)) && (sprite.blend == 2 || sprite.blend == 3)) featureBits |= kGsFogToBlack;

    // [DO_DIFFUSE_LIGHTING (flag 4) isn't ported: no shipped GPUSprite layer sets it; its sprites
    // are drawn unlit (times the self-illumination)]
    uniforms.features[0] = featureBits;

    // PS: f4_Params[0] zero, [1] (1, 1, +0x7C, +0x80), f4_Color (+0x68)
    setFloat4(uniforms.params[1], 1.0f, 1.0f, sprite.selfIllum, sprite.depthTransparency);
    for (int i = 0; i < kColorComponents; i++) uniforms.color[i] = sprite.color[i];
    return true;
}

}  // namespace

// Particle quads and mesh particles.
void Renderer::Impl::drawParticles(id<MTLRenderCommandEncoder> encoder, const ParticleDraw& draw,
                                   id<MTLBuffer> vertices, FrameStats& stats) {
    EncoderState& state = EncoderState::of(encoder);
    state.cullMode(MTLCullModeNone);
    state.vertexBuffer(vertices, 0, 0);
    [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                        indexCount:draw.batch->vertexCount / kVerticesPerQuad * kIndicesPerQuad
                         indexType:MTLIndexTypeUInt32
                       indexBuffer:quadIndices
                 indexBufferOffset:0
                     instanceCount:1
                        baseVertex:draw.batch->firstVertex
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

std::vector<const LyN::Particles::ParticleSystem*>
Renderer::Impl::idleParticleItems(const std::vector<ParticleDraw>& draws,
                                  const std::vector<DrawItem>& meshDraws) const {
    std::unordered_set<const LyN::Particles::ParticleSystem*> drawn;
    for (const ParticleDraw& draw : draws) drawn.insert(draw.batch->system);
    for (const DrawItem& draw : meshDraws) {
        if (draw.system) drawn.insert(draw.system);
    }

    // 0x4DC8F0: the item's flags are its elements' materials' masks; the 0x8 bit is a transparent layer's
    std::vector<const LyN::Particles::ParticleSystem*> systems;
    if (particleWorld) {
        for (const LyN::Particles::ParticleSystem& system : particleWorld->systems()) systems.push_back(&system);
    }

    for (const LyN::Particles::ParticleItem& item : runtimeParticles) systems.push_back(item.system);

    std::vector<const LyN::Particles::ParticleSystem*> idle;
    for (const LyN::Particles::ParticleSystem* system : systems) {
        if (drawn.count(system)) continue;

        const LyN::K3D::SectorList* sectors = nullptr;
        for (const LyN::Particles::Emitter& emitter : system->emitters) {
            const EmitterGpu* gpu = emitterGpuFind(&emitter);
            if (!gpu) continue;

            bool transparent = !gpu->layers.empty();
            for (const std::vector<DrawItem>& meshItems : gpu->meshItems) {
                for (const DrawItem& meshItem : meshItems) {
                    const GpuMaterial& material = *meshItem.material;
                    transparent |= (material.sfx ? material.sfx->p.blendMode : material.blendMode) != 0;
                }
            }

            if (transparent) sectors = &gpu->sectors;
        }

        if (sectors && particleItemSeen(*system, *sectors)) idle.push_back(system);
    }

    return idle;
}

// The particle systems' quads for this frame, and a draw per batch and material layer.
id<MTLBuffer> Renderer::Impl::buildParticles(const Camera& camera,
                                             std::vector<LyN::Particles::ParticleVertex>& vertices,
                                             std::vector<LyN::Particles::ParticleBatch>& batches,
                                             std::vector<ParticleDraw>& draws,
                                             std::vector<ParticleDraw>& refractionDraws) {
    if (!particleWorld && runtimeParticles.empty()) return nil;

    const Gear::Vec3 forward = camera.forward();
    const Gear::Vec3 right = camera.right();
    const Gear::Vec3 up = Gear::cross(right, forward);

    if (particleWorld) particleWorld->build(camera.position, right, up, forward, vertices, batches);

    // The run-time objects' systems after the scene's (the effects the gamecode duplicated)
    std::vector<const LyN::Particles::ParticleSystem*> runtimeSystems;
    for (const LyN::Particles::ParticleItem& item : runtimeParticles) runtimeSystems.push_back(item.system);
    LyN::Particles::quadsBuild(runtimeSystems, camera.position, right, up, forward, vertices, batches);
    if (vertices.empty()) return nil;

    u32 maxQuads = 0;
    for (const LyN::Particles::ParticleBatch& batch : batches) {
        maxQuads = std::max(maxQuads, batch.vertexCount / kVerticesPerQuad);
        const EmitterGpu* gpu = emitterGpuFind(batch.emitter);
        if (!gpu) continue;

        // The system's item, in its object's sectors (0x4DCC80), collected by the view's traversal (0x47D820)
        if (!particleItemSeen(*batch.system, gpu->sectors)) continue;

        for (const GpuMaterial* material : gpu->layers) draws.push_back({&batch, material, gpu});
        for (const GpuMaterial* material : gpu->refractionLayers) refractionDraws.push_back({&batch, material, gpu});
    }

    if (maxQuads > quadIndexCapacity) {
        quadIndexCapacity = std::max(maxQuads, kMinQuadIndexCapacity);
        std::vector<u32> indices(size_t(quadIndexCapacity) * kIndicesPerQuad);
        for (u32 quad = 0; quad < quadIndexCapacity; quad++) {
            const u32 quadCorners[kIndicesPerQuad] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < kIndicesPerQuad; k++)
                indices[quad * kIndicesPerQuad + k] = quad * kVerticesPerQuad + quadCorners[k];
        }

        quadIndices = [device newBufferWithBytes:indices.data()
                                          length:indices.size() * sizeof(u32)
                                         options:MTLResourceStorageModeShared];
    }

    return frameBuffers.take(device, shFrameStamp, vertices.data(),
                             vertices.size() * sizeof(LyN::Particles::ParticleVertex));
}

// A mesh particle emitter's draws, per mesh: its parts with the materials of the mesh's own
// .mat, at the origin (placed per particle each frame).
void Renderer::Impl::setupMeshParticles(EmitterGpu& gpu, const LyN::Particles::Emitter& emitter,
                                        LyN::K3D::Assets& assets) {
    for (u32 meshKey : emitter.def->meshes) {
        std::vector<DrawItem>& items = gpu.meshItems.emplace_back();
        auto mesh = meshKey ? assets.mesh(meshKey) : nullptr;
        if (!mesh || mesh->render.vertices.empty()) continue;

        const GpuMesh& gpuMesh = uploadMesh(meshKey, *mesh);
        DrawUniforms uniforms = gpu.uniforms;
        uniforms.features2[0] = mesh->render.hasColor ? 1 : 0;  // USE_RLI1
        auto materialList = mesh->materialListKey ? assets.materialList(mesh->materialListKey) : nullptr;
        const Gear::Vec3 center = (mesh->render.boundsMin + mesh->render.boundsMax) * 0.5f;
        const f32 radius = Gear::length(mesh->render.boundsMax - mesh->render.boundsMin) * 0.5f;

        for (size_t partIndex = 0; partIndex < gpuMesh.parts.size(); partIndex++) {
            // 0x4EAAA0: past the list's end its last entry (0xFFFF, the default material: [I] not drawn)
            const u32 materialId = gpuMesh.parts[partIndex].materialId;
            const u32 mtaKey = (materialList && !materialList->empty() && materialId != kDefaultMaterialId)
                                   ? (*materialList)[std::min<size_t>(materialId, materialList->size() - 1)]
                                   : 0;

            for (int layer : drawnLayers(mtaKey, assets)) {
                const GpuMaterial* material = gpuMaterial(mtaKey, layer, assets);
                if (material->decal || material->sky) continue;
                items.push_back(DrawItem{&gpuMesh, &gpuMesh.parts[partIndex], material, white, uniforms, center, radius,
                                         0, mtaKey, layer});
            }

            for (const GpuMaterial* material : refractionLayers(mtaKey, assets))
                items.push_back(DrawItem{&gpuMesh, &gpuMesh.parts[partIndex], material, white, uniforms, center, radius,
                                         0, mtaKey, 0});
        }
    }
}

// This frame's mesh particles as draws, sorted into the passes like scene draws.
void Renderer::Impl::buildMeshParticles(std::vector<DrawItem>& opaqueOut, std::vector<DrawItem>& maskOut,
                                        std::vector<DrawItem>& blendOut, std::vector<DrawItem>& sfxOpaqueOut,
                                        std::vector<DrawItem>* refractionOut) {
    if ((!particleWorld && runtimeParticles.empty()) || debug.noParticles) return;

    std::vector<LyN::Particles::MeshParticle> particles;
    if (particleWorld) particleWorld->buildMeshes(particles);

    std::vector<const LyN::Particles::ParticleSystem*> runtimeSystems;
    for (const LyN::Particles::ParticleItem& item : runtimeParticles) runtimeSystems.push_back(item.system);
    LyN::Particles::meshesBuild(runtimeSystems, particles);
    std::unordered_map<const LyN::Particles::ParticleSystem*, bool> itemSeen;

    for (const LyN::Particles::MeshParticle& particle : particles) {
        const EmitterGpu* gpu = emitterGpuFind(particle.emitter);
        if (!gpu || particle.mesh >= gpu->meshItems.size()) continue;

        f32 scale = 0;
        for (int c = 0; c < 3; c++) {
            const Gear::Vec3 column{particle.transform.at(0, c), particle.transform.at(1, c),
                                    particle.transform.at(2, c)};
            scale = std::max(scale, Gear::length(column));
        }

        for (const DrawItem& meshItem : gpu->meshItems[particle.mesh]) {
            DrawItem item = meshItem;
            item.stencil = gpu->stencil;
            copyMatrix(particle.transform, item.uniforms.model);
            for (int c = 0; c < kColorComponents; c++) {
                item.uniforms.instanceColor[c] =
                    f32((particle.color >> (kBitsPerChannel * c)) & kChannelMask) / kChannelMax;
            }

            item.center = particle.transform.transformPoint(meshItem.center);
            item.radius = meshItem.radius * scale;
            item.system = particle.system;  // its emitter's mesh item, a child of the system's
            item.emitterIndex = u32(particle.emitter - particle.system->emitters.data());
            item.meshItem = particle.mesh + 1;

            // The mesh items are children of the system's item, which the lists add with it (0x4A93C0): they are
            // collected when the system's item is, whatever their particles' own bounds
            auto seen = itemSeen.find(particle.system);
            if (seen == itemSeen.end())
                seen = itemSeen.emplace(particle.system, particleItemSeen(*particle.system, gpu->sectors)).first;
            if (!seen->second) continue;

            if (item.material->refraction) {
                if (refractionOut) refractionOut->push_back(item);
                continue;
            }

            if (item.material->sfx) {
                // (a ternary on the list: an if/else here compiles to other instructions)
                (item.material->sfx->p.blendMode == 0 ? sfxOpaqueOut : blendOut).push_back(item);
                continue;
            }

            switch (item.material->alpha) {
                case LyN::K3D::AlphaMode::Opaque:
                    opaqueOut.push_back(item);
                    break;
                case LyN::K3D::AlphaMode::Mask:
                    maskOut.push_back(item);
                    break;
                case LyN::K3D::AlphaMode::Blend:
                    blendOut.push_back(item);
                    break;  // forward lights: encodeForward
            }
        }
    }
}

// The XMen trail's dynamic strips (ZOMBI.exe 0x543F40 / 0x53B300 / 0x543C50).
id<MTLBuffer> Renderer::Impl::buildTrails(const Camera& /*cam*/, std::vector<TrailVertex>& vertices,
                                          std::vector<TrailDraw>& draws) {
    if (!assets || debug.noSfx || Gear::switchGet("ZD_NO_TRAILS")) return nil;

    for (const LyN::K3D::TrailItem& item : runtimeTrails) {
        if (!item.trail) continue;
        const LyN::K3D::TrailDef& def = item.trail->def();
        const auto& points = item.trail->points();
        const auto& alpha = item.trail->alpha();

        if (points.size() < 2) continue;
        const Gear::Vec3 center = points.back();
        if (!viewSees(kItemViewports)) continue;  // the item's default viewport bits (0x47D820)
        if (debug.sectors && !sectorView.accepts(item.trail->sectors(), center, kTrailSectorRadius)) continue;

        auto materialList = assets->materialList(def.materialKey);
        if (!materialList || materialList->empty()) continue;
        const auto material = assets->material((*materialList)[0]);
        if (!material) continue;

        const LyN::K3D::MaterialLayer* layer = nullptr;
        for (const auto& candidate : material->layers)
            if (!candidate.inactive && candidate.isClass("VertexLitTransparency")) {
                layer = &candidate;
                break;
            }
        if (!layer) continue;

        const std::vector<LyN::K3D::TrailEdge> edges = item.trail->smoothedEdges();

        TrailDraw draw;
        draw.first = u32(vertices.size());
        draw.zList = def.zList;
        draw.center = center;
        draw.diffuse = layer->slotKey(0) ? texture(layer->slotKey(0), *assets) : white;

        // 0x4F6930 picks tech_Transparency_NoLighting for the active layer (+0x190 = 1).
        // The PC cache has only the plain VS for that technique (file 35, tech 1,
        // key 01840000000000A3); its USE_UV_TRANSFORM bit is absent even though
        // VFX_Light_Trail.mta stores a rotation modifier. Feed the unmodified UVs.
        draw.uniforms.uv[5] = 1.0f;
        draw.uniforms.uv[0] = 1.0f;
        std::copy(layer->vertexTransparency.color, layer->vertexTransparency.color + kColorComponents,
                  draw.uniforms.color);

        const u8 rgb[3] = {u8(def.color), u8(def.color >> kGreenShift), u8(def.color >> kBlueShift)};
        f32 distance = 0;
        auto makeVertex = [&](Gear::Vec3 position, f32 u, f32 v, f32 life) {
            TrailVertex out{{position.x, position.y, position.z},
                            {u, v},
                            {rgb[0], rgb[1], rgb[2], u8(std::clamp(life * kChannelMax + 0.5f, 0.0f, kChannelMax))}};

            vertices.push_back(out);
        };

        for (size_t i = 0; i + 1 < points.size(); i++) {
            const f32 segment = Gear::length(points[i + 1] - points[i]);

            // 0x53B300 writes four pairs for each history sample. Its alpha is the sample's
            // ring value across those four pairs; the UV follows the unsmoothed distance ring.
            for (int step = 0; step < kTrailPairsPerSample; step++) {
                const size_t j = i * kTrailPairsPerSample + size_t(step);
                const f32 uStart = (distance + segment * (f32(step) * 0.25f)) * def.uvScale;
                const f32 uEnd = (distance + segment * (f32(step + 1) * 0.25f)) * def.uvScale;
                const f32 alphaStart = alpha[j / kTrailPairsPerSample];
                const f32 alphaEnd = alpha[(j + 1) / kTrailPairsPerSample];
                const auto& edgeStart = edges[j];
                const auto& edgeEnd = edges[j + 1];

                makeVertex(edgeStart.first, uStart, 0, alphaStart);
                makeVertex(edgeStart.second, uStart, 1, alphaStart);
                makeVertex(edgeEnd.first, uEnd, 0, alphaEnd);
                makeVertex(edgeEnd.first, uEnd, 0, alphaEnd);
                makeVertex(edgeStart.second, uStart, 1, alphaStart);
                makeVertex(edgeEnd.second, uEnd, 1, alphaEnd);
            }

            distance += segment;
        }

        draw.count = u32(vertices.size()) - draw.first;
        if (draw.count) draws.push_back(draw);
    }

    if (Gear::switchGet("ZD_LOG_TRAILS") && !runtimeTrails.empty())
        Gear::traceWrite(Gear::Channel::Trails, "trails: %zu registered, %zu draws, %zu vertices\n",
                         runtimeTrails.size(), draws.size(), vertices.size());
    if (vertices.empty()) return nil;

    return frameBuffers.take(device, shFrameStamp, vertices.data(), vertices.size() * sizeof(TrailVertex));
}

id<MTLBuffer> Renderer::Impl::buildEffects(const Camera& camera, std::vector<LyN::Particles::ParticleVertex>& vertices,
                                           std::vector<EffectDraw>& draws) {
    if (!assets || debug.noSfx) return nil;

    for (const LyN::K3D::EffectModifier* modifier : runtimeEffects) {
        if (!modifier || !modifier->registered()) continue;
        const LyN::K3D::LineEffect& line = modifier->effect();
        const Gear::Vec3 start = line.vectors[0];
        const Gear::Vec3 end = line.vectors[1];
        const Gear::Vec3 axis = end - start;
        const f32 length2 = Gear::dot(axis, axis);

        if (length2 <= 0 || line.width <= 0) continue;
        const Gear::Vec3 center = (start + end) * 0.5f;
        if (!viewSees(kItemViewports)) continue;  // the item's default viewport bits (0x47D820)
        if (debug.sectors && !sectorView.accepts(modifier->sectors(), center, Gear::length(axis) * 0.5f + line.width))
            continue;

        auto materialList = assets->materialList(line.materialKey);
        if (!materialList || line.materialId >= materialList->size()) continue;
        const u32 mtaKey = (*materialList)[line.materialId];
        const auto corners = LyN::K3D::lineEffectCorners(line, camera.position);
        const f32 uv[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}};
        const u8 rgba[4] = {u8(line.color), u8(line.color >> kGreenShift), u8(line.color >> kBlueShift),
                            u8(line.color >> kAlphaShift)};
        const u32 first = u32(vertices.size());

        // 0x4DAEA0: two triangles, indices 0,1,2,2,3,0.
        for (u32 corner : {0u, 1u, 2u, 2u, 3u, 0u}) {
            const Gear::Vec3 position = corners[corner];
            vertices.push_back({{position.x, position.y, position.z},
                                {uv[corner][0], uv[corner][1]},
                                {line.vectors[2].x, line.vectors[2].y, line.vectors[2].z},
                                0,
                                {rgba[0], rgba[1], rgba[2], rgba[3]}});
        }

        DrawUniforms uniforms{};
        copyMatrix(Gear::Mat4::identity(), uniforms.model);
        std::fill(uniforms.instanceColor, uniforms.instanceColor + kColorComponents, 1.0f);
        uniforms.features2[0] = 1;
        if (LyN::K3D::sampleProbeClouds(probeClouds, center, uniforms.sh)) uniforms.params[0] = 1;

        for (int layer : drawnLayers(mtaKey, *assets)) {
            const GpuMaterial* material = gpuMaterial(mtaKey, layer, *assets);
            if (!material->sfx || material->sfx->refraction || material->sfx->p.blendMode == 0) continue;
            draws.push_back({first, kLineEffectVertexCount, line.zList, center, material, uniforms});
        }
    }

    if (vertices.empty()) return nil;

    return frameBuffers.take(device, shFrameStamp, vertices.data(),
                             vertices.size() * sizeof(LyN::Particles::ParticleVertex));
}

// The GPU sprite packs' draws: K3D_SpritePack's visual (0x548A90 -> 0x548960) with its GPUSprite
// material (the per-frame update 0x4FC9B0 and the draw setup 0x4FB890), material/GPUSprite.fx.
void Renderer::setSpritePacks(LyN::K3D::SpritePackManager* packs) { impl_->spritePacks = packs; }

id<MTLBuffer> Renderer::Impl::buildGpuSprites(const Camera& camera, std::vector<LyN::K3D::SpriteRecord>& sprites,
                                              std::vector<GpuSpriteDraw>& draws, bool viewFog) {
    if (!spritePacks || !assets || debug.noParticles || Gear::switchGet("ZD_NO_GPU_SPRITES")) return nil;

    const Gear::Vec3 forward = camera.forward();
    const Gear::Vec3 right = camera.right();
    const Gear::Vec3 up = Gear::cross(right, forward);
    const f64 clock = spritePacks->clock();

    for (const auto& group : spritePacks->groups()) {
        auto material = assets->material(group->materialKey);
        if (!material || material->layers.empty() || !material->layers[0].isClass("GPUSprite")) continue;

        const LyN::K3D::MaterialLayer& layer = material->layers[0];
        GpuSpriteUniforms baseUniforms;
        if (!gpuSpriteConstants(layer.gpuSprite, right, up, viewFog, baseUniforms)) continue;

        worldViewProj(Gear::Mat4::identity().m, baseUniforms.viewProj);  // the pack's world (0x4791A0's identity)

        // 0x4FB8FE: the texture when its key and enable are set, else the device's default (white)
        const u32 textureKey = layer.slotKey(0);
        id<MTLTexture> diffuse = textureKey ? texture(textureKey, *assets) : white;

        // 0x4FBA36: +0x5C 0..3 the blend states 0x25..0x28, else 0
        const u32 blend = layer.gpuSprite.blend <= kLastGpuSpriteBlend ? layer.gpuSprite.blend + 1 : 0;
        for (const auto& packPointer : group->packs) {
            LyN::K3D::SpritePack& pack = *packPointer;
            if (pack.count() == 0) continue;
            if (!viewSees(pack.viewportMask())) continue;  // the pack item's viewport bits (0x47D820)

            // The item's volume is the pack's box, its sectors those the box overlaps (0x4EBE80)
            const Gear::Vec3 boxMin = pack.boxMin();
            const Gear::Vec3 boxMax = pack.boxMax();
            const Gear::Vec3 center = (boxMin + boxMax) * 0.5f;

            if (debug.sectors) {
                LyN::K3D::SectorList sectors;
                if (sectorSystem) {
                    LyN::K3D::WorldBox worldBox;
                    worldBox.center = center;
                    worldBox.half = (boxMax - boxMin) * 0.5f;
                    sectors = sectorSystem->objectSectors(kAllSectorLayers, {}, &worldBox, false, center);
                }

                if (!sectorView.acceptsBox(sectors, boxMin, boxMax)) continue;
            }

            // 0x548A90: the expired sprites dropped (0x4EBE20 at the pack's time), then its ring
            // drawn from the oldest, in up to two ranges (0x548960), at the pack's time (f3_ExtraParam)
            pack.drawRetire(clock);
            if (pack.count() == 0) continue;

            GpuSpriteDraw draw;
            draw.first = u32(sprites.size());
            u32 slot = pack.head();
            for (u32 i = 0; i < pack.count(); i++, slot = (slot + 1) % LyN::K3D::SpritePack::kCapacity)
                sprites.push_back(pack.at(slot));

            draw.count = pack.count();
            draw.center = center;
            draw.blend = blend;
            draw.diffuse = diffuse;
            draw.uniforms = baseUniforms;
            draw.uniforms.extraParam[0] = pack.age(clock);
            draws.push_back(draw);
        }
    }

    if (Gear::traceOn(Gear::Channel::GpuSprites))
        Gear::traceWrite(Gear::Channel::GpuSprites, "gpu sprites: %zu draws, %zu sprites, clock %.3f\n", draws.size(),
                         sprites.size(), clock);
    if (sprites.empty()) return nil;

    return frameBuffers.take(device, shFrameStamp, sprites.data(), sprites.size() * sizeof(LyN::K3D::SpriteRecord));
}

}  // namespace Host::Render
