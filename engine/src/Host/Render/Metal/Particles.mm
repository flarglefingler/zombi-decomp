#include <algorithm>
#include <unordered_map>
#include <bit>

#include "Render/Metal/RendererImpl.h"
#include "K3D/EffectModifier.h"
#include "Gear/Logging/DebugSwitches.h"
#include "K3D/Material.h"
#include "K3D/Visibility.h"

// Particles (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   particles.mm                       (no class of its own)
//   trails.mm                          (no class of its own)
//   gpu_sprites.mm                     (no class of its own)

namespace Host::Render {

// Particle quads and mesh particles.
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
        if (debug.sectors && !sectorView.accepts(item.trail->sectors(), center, 3.0f)) continue;
        auto list = assets->materialList(def.materialKey);
        if (!list || list->empty()) continue;
        const auto material = assets->material((*list)[0]);
        if (!material) continue;
        const LyN::K3D::MaterialLayer* layer = nullptr;
        for (const auto& l : material->layers)
            if (!l.inactive && l.isClass("VertexLitTransparency")) {
                layer = &l;
                break;
            }
        if (!layer) continue;
        const std::vector<LyN::K3D::TrailEdge> edges = item.trail->smoothedEdges();

        TrailDraw d;
        d.first = u32(vertices.size());
        d.zList = def.zList;
        d.center = center;
        d.diffuse = layer->slotKey(0) ? texture(layer->slotKey(0), *assets) : white;

        // 0x4F6930 picks tech_Transparency_NoLighting for the active layer (+0x190 = 1).
        // The PC cache has only the plain VS for that technique (file 35, tech 1,
        // key 01840000000000A3); its USE_UV_TRANSFORM bit is absent even though
        // VFX_Light_Trail.mta stores a rotation modifier. Feed the unmodified UVs.
        d.uniforms.uv[0] = d.uniforms.uv[5] = 1.0f;
        std::copy(layer->vertexTransparency.color, layer->vertexTransparency.color + 4, d.uniforms.color);

        const u8 rgb[3] = {u8(def.color), u8(def.color >> 8), u8(def.color >> 16)};
        f32 distance = 0;
        auto makeVertex = [&](Gear::Vec3 p, f32 u, f32 v, f32 life) {
            TrailVertex out{
                {p.x, p.y, p.z}, {u, v}, {rgb[0], rgb[1], rgb[2], u8(std::clamp(life * 255.0f + 0.5f, 0.0f, 255.0f))}};
            vertices.push_back(out);
        };

        for (size_t i = 0; i + 1 < points.size(); i++) {
            const f32 segment = Gear::length(points[i + 1] - points[i]);

            // 0x53B300 writes four pairs for each history sample. Its alpha is the sample's
            // ring value across those four pairs; the UV follows the unsmoothed distance ring.
            for (int step = 0; step < 4; step++) {
                const size_t j = i * 4 + size_t(step);
                const f32 u0 = (distance + segment * (f32(step) * 0.25f)) * def.uvScale;
                const f32 u1 = (distance + segment * (f32(step + 1) * 0.25f)) * def.uvScale;
                const f32 a0 = alpha[j / 4], a1 = alpha[(j + 1) / 4];
                const auto& e0 = edges[j];
                const auto& e1 = edges[j + 1];

                makeVertex(e0.first, u0, 0, a0);
                makeVertex(e0.second, u0, 1, a0);
                makeVertex(e1.first, u1, 0, a1);
                makeVertex(e1.first, u1, 0, a1);
                makeVertex(e0.second, u0, 1, a0);
                makeVertex(e1.second, u1, 1, a1);
            }

            distance += segment;
        }

        d.count = u32(vertices.size()) - d.first;
        if (d.count) draws.push_back(d);
    }

    if (Gear::switchGet("ZD_LOG_TRAILS") && !runtimeTrails.empty())
        LOG_INFO("trails: %zu registered, %zu draws, %zu vertices", runtimeTrails.size(), draws.size(),
                 vertices.size());
    if (vertices.empty()) return nil;

    return frameBuffers.take(device, shFrameStamp, vertices.data(), vertices.size() * sizeof(TrailVertex));
}

id<MTLBuffer> Renderer::Impl::buildEffects(const Camera& cam, std::vector<LyN::Particles::ParticleVertex>& vertices,
                                           std::vector<EffectDraw>& draws) {
    if (!assets || debug.noSfx) return nil;
    for (const LyN::K3D::EffectModifier* modifier : runtimeEffects) {
        if (!modifier || !modifier->registered()) continue;
        const LyN::K3D::LineEffect& line = modifier->effect();
        const Gear::Vec3 a = line.vectors[0], b = line.vectors[1];
        const Gear::Vec3 axis = b - a;
        const f32 length2 = Gear::dot(axis, axis);

        if (length2 <= 0 || line.width <= 0) continue;
        const Gear::Vec3 center = (a + b) * 0.5f;
        if (!viewSees(kItemViewports)) continue;  // the item's default viewport bits (0x47D820)
        if (debug.sectors && !sectorView.accepts(modifier->sectors(), center, Gear::length(axis) * 0.5f + line.width))
            continue;
        auto list = assets->materialList(line.materialKey);
        if (!list || line.materialId >= list->size()) continue;
        const u32 mta = (*list)[line.materialId];
        const auto corners = LyN::K3D::lineEffectCorners(line, cam.position);
        const f32 uv[4][2] = {{0, 0}, {0, 1}, {1, 1}, {1, 0}};
        const u8 rgba[4] = {u8(line.color), u8(line.color >> 8), u8(line.color >> 16), u8(line.color >> 24)};
        const u32 first = u32(vertices.size());

        // 0x4DAEA0: two triangles, indices 0,1,2,2,3,0.
        for (u32 corner : {0u, 1u, 2u, 2u, 3u, 0u}) {
            const Gear::Vec3 p = corners[corner];
            vertices.push_back({{p.x, p.y, p.z},
                                {uv[corner][0], uv[corner][1]},
                                {line.vectors[2].x, line.vectors[2].y, line.vectors[2].z},
                                0,
                                {rgba[0], rgba[1], rgba[2], rgba[3]}});
        }

        DrawUniforms uniforms{};
        copyMatrix(Gear::Mat4::identity(), uniforms.model);
        std::fill(uniforms.instanceColor, uniforms.instanceColor + 4, 1.0f);
        uniforms.features2[0] = 1;
        if (LyN::K3D::sampleProbeClouds(probeClouds, center, uniforms.sh)) uniforms.params[0] = 1;
        for (int layer : drawnLayers(mta, *assets)) {
            const GpuMaterial* material = gpuMaterial(mta, layer, *assets);
            if (!material->sfx || material->sfx->refraction || material->sfx->p.blendMode == 0) continue;
            draws.push_back({first, 6, line.zList, center, material, uniforms});
        }
    }

    if (vertices.empty()) return nil;
    return frameBuffers.take(device, shFrameStamp, vertices.data(),
                             vertices.size() * sizeof(LyN::Particles::ParticleVertex));
}

// The GPU sprite packs' draws: K3D_SpritePack's visual (0x548A90 -> 0x548960) with its GPUSprite
// material (the per-frame update 0x4FC9B0 and the draw setup 0x4FB890), material/GPUSprite.fx.
namespace {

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

void set4(f32 out[4], f32 x, f32 y, f32 z, f32 w) { out[0] = x, out[1] = y, out[2] = z, out[3] = w; }

// The constants 0x4FB890 sets for a GPUSprite layer (VS_MatConst c17 from +0xD0, PS_MatConst c5)
// and its defines, with 0x4FC9B0's extrusion axes from the device's inverse view (+0x120: its first
// row the camera's right, its second its up: the view 0x4772B0 pushes is the render camera's with
// its second row, the camera's down, negated). False when the layer's sprites aren't drawn here.
bool gpuSpriteConstants(const LyN::K3D::MaterialLayer::GpuSprite& g, Gear::Vec3 right, Gear::Vec3 up, bool viewFog,
                        GpuSpriteUniforms& u) {
    namespace F = LyN::K3D::GpuSpriteFlags;
    u = {};  // memset(+0xD0, 0, 0xC0)

    // +0xD0: the clock +0xD4 only the no-extrusion path reads
    set4(u.fades, 1.0f / g.nearFade, 0.0f, g.animSpeed, 0.0f);

    // 0x4FBAF5: the extrusion mode (+0x88) -> USE_EXTRUSION_BIT0/1 and f4_ExtCoefOp
    set4(u.extCoefOp, 1.0f, 1.0f, 0.0f, 0.0f);  // +0x120
    u32 bits = 1;
    switch (g.extrusion) {
        case 1:
            bits = 2;
            break;                                       // PLANAR_Z
        case 2:
            bits = 3;
            break;                                       // PLANAR
        case 3:
        case 5:
            set4(u.extCoefOp, 1.0f, 1.0f, 0.0f, 1.0f);
            break;   // standing
        case 4:
        case 6:
            set4(u.extCoefOp, 1.0f, 1.0f, 0.0f, -1.0f);
            break;  // hanging
        case 7:
            bits = 0;
            break;                                       // none: the mesh path
        default:
            break;                                                // 0 and above 7: CONST_AXIS
    }

    if (bits == 0) return false;  // [the no-extrusion path isn't ported: no shipped pack layer uses it]
    u.features[1] = bits;

    // 0x4FC9B0: the axes by the mode (others keep the zeros)
    Gear::Vec3 axis1{}, axis2{};
    switch (g.extrusion) {
        case 0:
            axis1 = right, axis2 = up;
            break;
        case 3:
        case 4:
            axis1 = right, axis2 = {0, 0, 1};
            break;
        case 5:
        case 6: {
            axis1 = right;
            const Gear::Vec3 v{up.x, up.y, up.z + 1.0f};
            const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);  // 0x498C00: zero stays zero
            axis2 = l != 0.0f ? v * (1.0f / l) : Gear::Vec3{};

            break;
        }
        default:
            break;
    }

    set4(u.extrusionDir1Anim, axis1.x, axis1.y, axis1.z, 0.0f);
    set4(u.extrusionDir2, axis2.x, axis2.y, axis2.z, 0.0f);
    set4(u.subSprScale, 0.0f, 0.0f, g.spriteScale[0], g.spriteScale[1]);  // +0x110
    set4(u.scaleSpeed, g.scaleSpeed[0], g.scaleSpeed[1], 0.0f, 0.0f);     // +0x170

    // The cosine and sine series of 2 pi a, a in [-0.5, 0.5] (+0x140, +0x150)
    set4(u.cosSeries, std::bit_cast<f32>(0x3F800000u), std::bit_cast<f32>(0xC19AB6AFu), std::bit_cast<f32>(0x4283E0F9u),
         std::bit_cast<f32>(0xC2A4A9E2u));
    set4(u.sinSeries, std::bit_cast<f32>(0x40CBF12Cu), std::bit_cast<f32>(0xC2255DE7u), std::bit_cast<f32>(0x42A52625u),
         std::bit_cast<f32>(0xC299696Cu));
    set4(u.accelPosRot, g.acceleration[0], g.acceleration[1], g.acceleration[2], g.rotationSpeed);  // +0x100

    // f4_FadeInOut (+0x180): in over fadeIn, out over fadeOut, of the normalised time; none when 0
    if (g.fadeIn == 0.0f)
        u.fadeInOut[0] = 0.0f, u.fadeInOut[2] = 1.0f;
    else
        u.fadeInOut[0] = 1.0f / g.fadeIn, u.fadeInOut[2] = 0.0f;
    if (g.fadeOut == 0.0f)
        u.fadeInOut[1] = 0.0f, u.fadeInOut[3] = 1.0f;
    else
        u.fadeInOut[1] = -1.0f / g.fadeOut, u.fadeInOut[3] = -u.fadeInOut[1];
    u32 f = 0;

    if (g.flags & F::kTexAnim) {
        const u32 cols = g.animTiles[0], rows = g.animTiles[1];
        u.extrusionDir1Anim[3] = 1.0f / f32(i32(cols * rows));          // +0xEC
        u.animConst[0] = f32(i32(cols)) * std::bit_cast<f32>(0x3F7FF972u);  // 0.9999 (DAT_00D250B8)
        u.animConst[1] = f32(i32(rows)) * std::bit_cast<f32>(0x3F7FF972u);
        f |= kGsTexAnim;
        if (g.flags & F::kSubSprite) {
            u.animConst[2] = 1.0f / f32(i32(cols * g.subSprites[0]));
            u.animConst[3] = 1.0f / f32(i32(rows * g.subSprites[1]));
            u.subSprScale[0] = f32(i32(g.subSprites[0]));
            u.subSprScale[1] = f32(i32(g.subSprites[1]));
            f |= kGsSubSprite;
        } else {
            u.animConst[2] = 1.0f / f32(i32(cols));
            u.animConst[3] = 1.0f / f32(i32(rows));
        }

        if (g.flags & F::kTexAnimClamp) f |= kGsTexAnimClamp;
    } else if (g.flags & F::kSubSprite) {
        u.subSprScale[0] = 1.0f / f32(i32(g.subSprites[0]));
        u.subSprScale[1] = 1.0f / f32(i32(g.subSprites[1]));
        f |= kGsSubSprite;
    }

    if (g.flags & F::kDepthTransparency) f |= kGsDepthTransparency;
    if (g.flags & F::kRotation) f |= kGsRotation;
    if (g.flags & F::kRotationMod) f |= kGsRotationMod;

    // USE_FOG kept in the pixel shader's mask with flag 2 (0x4FB94D), on while the view has fog
    // (0x4C96C0); the additive blend states fog to black (0x5AFA10)
    if ((g.flags & F::kFog) && viewFog) f |= kGsFog;

    // USE_SMOG kept with flag 1 (0x4FB923), while the smog buffer exists (0x4C96C0: the shader reads
    // FrameUniforms.smog.z)
    if (g.flags & F::kSmog) f |= kGsSmog;

    // the fog (and smog) colour of the additive blend states is black (the same register, 0x5AFA10)
    if ((f & (kGsFog | kGsSmog)) && (g.blend == 2 || g.blend == 3)) f |= kGsFogToBlack;

    // [DO_DIFFUSE_LIGHTING (flag 4) isn't ported: no shipped GPUSprite layer sets it; its sprites
    // are drawn unlit (times the self-illumination)]
    u.features[0] = f;

    // PS: f4_Params[0] zero, [1] (1, 1, +0x7C, +0x80), f4_Color (+0x68)
    set4(u.params[1], 1.0f, 1.0f, g.selfIllum, g.depthTransparency);
    for (int i = 0; i < 4; i++) u.color[i] = g.color[i];
    return true;
}

}  // namespace

void Renderer::setSpritePacks(LyN::K3D::SpritePackManager* packs) { impl_->spritePacks = packs; }

id<MTLBuffer> Renderer::Impl::buildGpuSprites(const Camera& cam, std::vector<LyN::K3D::SpriteRecord>& sprites,
                                              std::vector<GpuSpriteDraw>& draws, bool viewFog) {
    if (!spritePacks || !assets || debug.noParticles || Gear::switchGet("ZD_NO_GPU_SPRITES")) return nil;
    const Gear::Vec3 forward = cam.forward(), right = cam.right();
    const Gear::Vec3 up = Gear::cross(right, forward);
    const f64 clock = spritePacks->clock();

    for (const auto& group : spritePacks->groups()) {
        auto mta = assets->material(group->materialKey);
        if (!mta || mta->layers.empty() || !mta->layers[0].isClass("GPUSprite")) continue;
        const LyN::K3D::MaterialLayer& layer = mta->layers[0];
        GpuSpriteUniforms base;
        if (!gpuSpriteConstants(layer.gpuSprite, right, up, viewFog, base)) continue;
        worldViewProj(Gear::Mat4::identity().m, base.viewProj);  // the pack's world (0x4791A0's identity)

        // 0x4FB8FE: the texture when its key and enable are set, else the device's default (white)
        const u32 tex = layer.slotKey(0);
        id<MTLTexture> diffuse = tex ? texture(tex, *assets) : white;

        // 0x4FBA36: +0x5C 0..3 the blend states 0x25..0x28, else 0
        const u32 blend = layer.gpuSprite.blend <= 3 ? layer.gpuSprite.blend + 1 : 0;
        for (const auto& packPtr : group->packs) {
            LyN::K3D::SpritePack& pack = *packPtr;
            if (pack.count() == 0) continue;
            if (!viewSees(pack.viewportMask())) continue;  // the pack item's viewport bits (0x47D820)

            // The item's volume is the pack's box, its sectors those the box overlaps (0x4EBE80)
            const Gear::Vec3 lo = pack.boxMin(), hi = pack.boxMax();
            const Gear::Vec3 center = (lo + hi) * 0.5f;
            if (debug.sectors) {
                LyN::K3D::SectorList sectors;
                if (sectorSystem) {
                    LyN::K3D::WorldBox wb;
                    wb.center = center;
                    wb.half = (hi - lo) * 0.5f;
                    sectors = sectorSystem->objectSectors(0xFF, {}, &wb, false, center);
                }

                if (!sectorView.acceptsBox(sectors, lo, hi)) continue;
            }

            // 0x548A90: the expired sprites dropped (0x4EBE20 at the pack's time), then its ring
            // drawn from the oldest, in up to two ranges (0x548960), at the pack's time (f3_ExtraParam)
            pack.drawRetire(clock);
            if (pack.count() == 0) continue;
            GpuSpriteDraw d;
            d.first = u32(sprites.size());
            for (u32 i = 0, slot = pack.head(); i < pack.count();
                 i++, slot = (slot + 1) % LyN::K3D::SpritePack::kCapacity)
                sprites.push_back(pack.at(slot));
            d.count = pack.count();
            d.center = center;
            d.blend = blend;
            d.diffuse = diffuse;
            d.uniforms = base;
            d.uniforms.extraParam[0] = pack.age(clock);
            draws.push_back(d);
        }
    }

    if (Gear::switchGet("ZD_LOG_GPU_SPRITES"))
        LOG_INFO("gpu sprites: %zu draws, %zu sprites, clock %.3f", draws.size(), sprites.size(), clock);
    if (sprites.empty()) return nil;
    return frameBuffers.take(device, shFrameStamp, sprites.data(), sprites.size() * sizeof(LyN::K3D::SpriteRecord));
}

}  // namespace Host::Render
