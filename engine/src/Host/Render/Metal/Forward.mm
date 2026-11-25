// The forward pass, the exe's transparency list: everything that is drawn over the lit scene, sorted back
// to front. It holds the list's draws (BasicRabbids layers with vertex lights, SplashRabbids layers, particle
// batches, trails, effects, GPU sprite packs and the light shafts' composite), the lights and cube maps a
// forward draw gets, the constants and bindings of a SplashRabbids draw, and the refraction copies (a
// refracting draw first copies the scene under itself, then reads that copy).
// Specified by docs/formats/render_order.md (the whole frame's order) and docs/deviations.md T312 (what of
// the sort is not mirrored).
#include "Render/Metal/RendererImpl.h"
#include "Render/Metal/Device.h"

#include <unordered_map>

#include "K3D/WorldVisuals.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"

namespace Host::Render {

namespace {

// How many floats the constants' blocks copy
constexpr int kVec4Floats = 4;           // one float4 of a constants block
constexpr int kMat4Floats = 16;          // a model matrix
constexpr int kShFloats = 16;            // the spherical harmonics of the precomputed light
constexpr int kCurveTableFloats = 48;    // 12 float4: the curves as linear segments (SfxUniforms.curveTables)
constexpr int kUvMatrixFloats = 24;      // 6 float4: three mappers, two rows each (SfxUniforms.uvMat)
constexpr int kParamsFloats = 8;         // 2 float4 (SfxUniforms.params)
constexpr int kForwardLightSlots = 12;   // a draw's light indices (DrawUniforms.forwardLights, SfxUniforms.lights)
constexpr int kUvMapperCount = 3;        // the three UV mappers of a SplashRabbids layer
constexpr int kRgbComponents = 3;        // the lightmap's scale and offset scale their first three components

// A SplashRabbids draw's blend modes (SplashParams.blendMode, LyN/K3D/Material.h)
constexpr u32 kBlendAdditive = 3;
constexpr u32 kBlendOneOne = 4;
// (the forward pipelines are indexed by blend modes 0..4; `std::min(blendMode, 4u)` keeps its literal: a named
// constant would be bound by reference and change the instructions)

// A SplashRabbids draw's textures (the order of its bindings) and the cube maps after them
constexpr int kSfxTextureCount = 7;  // diffuse, normal, encoded, refract1, refract2, back buffer copy, lightmap
constexpr int kBoxEnvCount = 2;  // BOX_ENV0 and BOX_ENV1
constexpr int kBoxEnvTextureSlot = 8;  // the fragment texture slot of BOX_ENV0 (BOX_ENV1 follows)
constexpr int kBoxEnvCountIndex = 2;  // BOX_ENV0's place in lightCounts / forwardCounts (light index + 1)

// The encoder's slots (the pass's constants)
constexpr NSUInteger kFrameUniformsSlot = 1;  // FrameUniforms, vertex and fragment
constexpr NSUInteger kDrawUniformsSlot = 2;  // a draw's constants, vertex and fragment
constexpr NSUInteger kSceneDepthTextureSlot = 7;
constexpr NSUInteger kSmogTextureSlot = 12;  // samp_SmogBuffer (0x4BE060)

// The mask of every light group for a forward draw's light pick
constexpr u8 kAllLightMasks = 0xFF;

// What a draw of the list is made of
constexpr int kVerticesPerSprite = 6;  // a GPU sprite is a quad of two triangles

// The kind of an entry's render item lives in the top bits of its group key; the rest tells the item apart
constexpr int kGroupKindShift = 62;
constexpr u64 kInstance = 1ull << kGroupKindShift;
constexpr u64 kSystem = 2ull << kGroupKindShift;
constexpr u64 kMeshItem = 3ull << kGroupKindShift;
constexpr int kEmitterAddressShift = 8;  // a mesh particle's group: its emitter's address, then its mesh item

}  // namespace

// A forward BasicRabbids draw with vertex lights (DIFFUSE_LIGHTING or SPECULAR_LIGHTING).
bool Renderer::Impl::litForward(const DrawItem& draw) {
    namespace F = LyN::K3D::BasicRabbidsFlags;
    return draw.material->forwardFlags & (F::kDiffuseLighting | F::kSpecularLighting);
}

// A forward BasicRabbids draw's lights and cube maps; the key builder masks BOX_ENV0/1 out
// without the flag.
void Renderer::Impl::setForwardLights(DrawUniforms& uniforms, const ForwardLights& lights, bool boxEnv) {
    std::copy(lights.index, lights.index + kForwardLightSlots, uniforms.forwardLights);
    uniforms.forwardCounts[0] = lights.omni;
    uniforms.forwardCounts[1] = lights.spot;
    uniforms.forwardCounts[2] = boxEnv ? lights.env[0] : 0;
    uniforms.forwardCounts[3] = boxEnv ? lights.env[1] : 0;
}

// A SplashRabbids draw's constants: the material's, this frame's clocks, the instance's.
SfxUniforms Renderer::Impl::sfxUniforms(const SfxMaterial& material, const DrawUniforms& drawUniforms,
                                        const ForwardLights& lights, bool viewFog, f32 precomp) const {
    SfxUniforms uniforms{};
    std::copy(drawUniforms.model, drawUniforms.model + kMat4Floats, uniforms.model);
    worldViewProj(drawUniforms.model, uniforms.modelViewProj);
    std::copy(material.curvesNow, material.curvesNow + kVec4Floats, uniforms.curves);
    std::copy(material.anim, material.anim + kVec4Floats, uniforms.anim);
    std::copy(material.noiseSpeed, material.noiseSpeed + kVec4Floats, uniforms.noiseSpeed);
    std::copy(material.noiseIntensity, material.noiseIntensity + kVec4Floats, uniforms.noiseIntensity);
    std::copy(material.noiseScale, material.noiseScale + kVec4Floats, uniforms.noiseScale);
    std::copy(material.animLines, material.animLines + kVec4Floats, uniforms.animLines);
    std::copy(material.fades, material.fades + kVec4Floats, uniforms.fades);
    std::copy(&material.curveTables[0][0], &material.curveTables[0][0] + kCurveTableFloats,
              &uniforms.curveTables[0][0]);
    std::copy(&material.uvMat[0][0], &material.uvMat[0][0] + kUvMatrixFloats, &uniforms.uvMat[0][0]);

    // A planar mapper with the world gizmo (0x5A51E0 case 3) takes the draw's world matrix
    // (0x5A7E40 passes the render instance to 0x5A49D0), so its UVs follow world space.
    for (int mapper = 0; mapper < kUvMapperCount; mapper++) {
        if (material.p.uv[mapper].planarWorld()) {
            LyN::K3D::planarWorldGizmo(drawUniforms.model, &uniforms.uvMat[2 * mapper][0]);
        }
    }

    std::copy(&material.params[0][0], &material.params[0][0] + kParamsFloats, &uniforms.params[0][0]);
    std::copy(material.color, material.color + kVec4Floats, uniforms.color);
    std::copy(material.refractParam, material.refractParam + kVec4Floats, uniforms.refractParam);
    std::copy(drawUniforms.instanceColor, drawUniforms.instanceColor + kVec4Floats, uniforms.instanceColor);
    const bool gbuffer = material.p.blendMode == 0;
    uniforms.features[0] = material.features;

    // USE_FOG: the material allows it and the view has fog on (0x4C96C0)
    if (!gbuffer && viewFog && (material.p.flags & LyN::K3D::SplashFlags::kFog)) {
        uniforms.features[0] |= Sfx::kFog;
    }

    // USE_SMOG: the layer allows it (0x5017C0, flag 4), and the pass keeps it while the smog buffer
    // exists (0x4C96C0: the shader reads FrameUniforms.smog.z)
    if (!gbuffer && (material.p.flags & LyN::K3D::SplashFlags::kSmog)) {
        uniforms.features[3] = Sfx::kSmog;
    }

    // The fog colour follows the draw's blend state (0x5AFA10: its bits 26-28, set by the 5th
    // argument of 0x5AAFE0): 1 (black) for the additive states 0x27 / 0x28, 0 (the settings'
    // colour) for blend state 0, which a refracting draw uses even in blend mode 3 (0x5017C0)
    if ((material.p.blendMode == kBlendAdditive || material.p.blendMode == kBlendOneOne) && !material.refraction) {
        uniforms.features[0] |= Sfx::kFogToBlack;
    }

    // Precomputed lighting only for the G-buffer and lit forward draws (USE_SH is masked out
    // of unlit ones).
    if (gbuffer || material.lit) {
        uniforms.features[1] = drawUniforms.params[0] > 0 ? 1 : 0;
        std::copy(drawUniforms.sh, drawUniforms.sh + kShFloats, uniforms.sh);
        std::copy(drawUniforms.lmScale, drawUniforms.lmScale + kVec4Floats, uniforms.lmScale);
        std::copy(drawUniforms.lmOffset, drawUniforms.lmOffset + kVec4Floats, uniforms.lmOffset);
        if (precomp != 1.0f) {  // 0x5AF630
            for (f32& coefficient : uniforms.sh) {
                coefficient *= precomp;
            }

            for (int i = 0; i < kRgbComponents; i++) {
                uniforms.lmScale[i] *= precomp;
                uniforms.lmOffset[i] *= precomp;
            }
        }
    }

    uniforms.features[2] = drawUniforms.features2[0] & 1;  // the mesh has vertex colours
    std::copy(lights.index, lights.index + kForwardLightSlots, uniforms.lights);
    uniforms.lightCounts[0] = lights.omni;
    uniforms.lightCounts[1] = lights.spot;
    uniforms.lightCounts[2] = lights.env[0];
    uniforms.lightCounts[3] = lights.env[1];

    return uniforms;
}

// Binds a SplashRabbids draw's constants and textures. `backBufferCopy` is what samp_BackBufferCopy
// reads (the copy target, or the scene for tech_BackBufferCopy).
void Renderer::Impl::bindSfx(id<MTLRenderCommandEncoder> encoder, const SfxMaterial& material,
                             const SfxUniforms& uniforms, id<MTLTexture> lightmap, id<MTLTexture> backBufferCopy) {
    [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:kDrawUniformsSlot];
    [encoder setFragmentBytes:&uniforms length:sizeof(uniforms) atIndex:kDrawUniformsSlot];
    id<MTLTexture> textures[kSfxTextureCount] = {
        material.diffuse,
        material.normal,
        material.encoded,
        material.refract1,
        material.refract2,
        backBufferCopy ? backBufferCopy : white,
        lightmap ? lightmap : white,
    };
    EncoderState& state = EncoderState::of(encoder);
    for (int i = 0; i < kSfxTextureCount; i++) {
        state.fragmentTexture(textures[i], i);
    }

    // The diffuse's own address modes (0x54D430; the one shipped user is the burner halo's mirrored arc,
    // VFX_Fire_GazFlameHalo_01_DA): every draw sets its state, as the next draw may not have one
    state.fragmentSampler(material.diffuseSampler ? material.diffuseSampler : sampler, 0);
    for (int k = 0; k < kBoxEnvCount; k++) {
        state.fragmentTexture(forwardEnvMap(uniforms.lightCounts[kBoxEnvCountIndex + k]), kBoxEnvTextureSlot + k);
    }
}

// A forward draw's BOX_ENV0/1 cubemap: its environment light's this frame (light index + 1).
id<MTLTexture> Renderer::Impl::forwardEnvMap(u32 lightPlusOne) const {
    if (lightPlusOne == 0 || lightPlusOne > envCubeOf.size() || !envCubeOf[lightPlusOne - 1]) return blackCube;
    return envCubeOf[lightPlusOne - 1];
}

// The transparency pass (0x4809E0; the whole frame's order is docs/formats/render_order.md, what isn't
// mirrored of the sort, equal keys among them, deviations.md T312). The transparent list is sorted
// (0x4A9F40, keys from 0x4D10D0: (depth bits >> 3) | (ZList << 29), radix-sorted): by the .vii's (or the .par's)
// ZList, then back to front by the view depth of the bounding centre. A part's layers share a
// centre, so the stable sort keeps them in layer order. A refracting SplashRabbids draw
// (render flag 0x4000000) first copies the scene under itself into the copy target with
// tech_BackBufferCopy (depth tested and written), then draws reading that copy with blend
// state 0. The copy target is cleared once per frame and kept between objects. Particle
// batches sort with the rest by their system's position. The run-time objects' forward SplashRabbids
// layers (a material animation instance's, visual_items.mm) sort with the rest, skinned through
// FW_vs_Main_Skinning and with their depth range (draw mask 0x100) as in the G-buffer, and so do their
// Projector layers with projections (Projectors.mm).
//
// Kept whole (about 340 lines), as the original's pass is one function: its steps (collect the entries, sort them,
// log them, copy the opaque depth, draw each entry) share a dozen locals, and Renderer::Impl is a private nested
// type, so a step cannot be a free function without a header edit; a lambda per step would move the encoder's
// state cache and the pass's Metal calls out of their order of reading.
void Renderer::Impl::encodeForward(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                                   const Camera& camera, const Frustum& frustum, id<MTLBuffer> frameLights,
                                   const std::vector<DrawItem>& meshBlend,
                                   const std::vector<ParticleDraw>& particleDraws, id<MTLBuffer> particleVertices,
                                   const std::vector<TrailDraw>& trailDraws, id<MTLBuffer> trailVertices,
                                   const std::vector<EffectDraw>& effectDraws, id<MTLBuffer> effectVertices,
                                   const std::vector<GpuSpriteDraw>& spriteDraws, id<MTLBuffer> spriteVertices,
                                   FrameStats& stats) {
    frameBuffers.attach(shFrameStamp, commandBuffer);  // the buffers this frame made are free again once it completes

    struct Entry {
        const DrawItem* item;
        const ParticleDraw* particles;
        const TrailDraw* trail;
        const EffectDraw* effect;
        const GpuSpriteDraw* sprites;
        u8 zList;
        f32 depth = 0;  // the view depth of its item's centre (logged)
        u32 key = 0;  // 0x4D10D0 of its item
        u64 group = 0;  // its render item: 0 alone, else an instance's or a particle system's draws
        u32 sub = 0;  // its place in its item: a particle system draws its emitters in order
        Gear::Vec3 centre;  // its item's centre
    };

    const Gear::Vec3 forward = camera.forward();
    postDepth = zReadRT;  // GBufferZRead's, until a forward draw may write depth
    std::vector<Entry> entries;
    entries.reserve(blend.size() + particleDraws.size() + trailDraws.size() + effectDraws.size());
    bool anySfx = !particleDraws.empty() || !effectDraws.empty();

    // The entries in the order this engine collects them (the exe's, 0x4A93C0, is the sector
    // traversal's: deviations.md T312); each is a part or layer of a render item
    const std::vector<DrawItem>* lists[] = {&blend, &meshBlend, &itemBlend};
    for (const std::vector<DrawItem>* list : lists) {
        for (const DrawItem& draw : *list) {
            // a SelfIllum layer whose pass mask (0x4F5FA0) isn't the transparency list's 8 isn't in this list: the
            // frame draws it after the lights (finalShadingOrder, FinalShading.mm) or in no list
            if (draw.material->selfIllumFinalShading || draw.material->selfIllumUnlisted) continue;
            if (!visible(frustum, draw)) continue;
            Entry entry{&draw, nullptr, nullptr, nullptr, nullptr, draw.zList};
            entry.centre = draw.center;

            // a mesh particle: its emitter's mesh item (0x490470), a child of its system's item (0x4DCAA0)
            if (draw.system) {
                const LyN::Particles::Emitter& emitter = draw.system->emitters[draw.emitterIndex];
                const u64 emitterAddress = u64(reinterpret_cast<uintptr_t>(&emitter));
                entry.group = kMeshItem | (emitterAddress << kEmitterAddressShift) | draw.meshItem;

                // its volume through its matrix (0x4D10D0)
                entry.centre = LyN::Particles::meshItemCentre(*draw.system, emitter);
                entry.zList = draw.system->zList;  // copied from the system's item (0x490850)
            } else if (draw.item) {
                entry.group = kInstance | draw.item;
            }

            entries.push_back(entry);
            anySfx |= draw.material->sfx != nullptr;
        }
    }

    for (const ParticleDraw& particleDraw : particleDraws) {
        Entry entry{nullptr, &particleDraw, nullptr, nullptr, nullptr, particleDraw.batch->system->zList};

        // its volume's centre through its matrix (0x4D10D0)
        entry.centre = LyN::Particles::itemCentre(*particleDraw.batch->system);
        entry.group = kSystem | reinterpret_cast<uintptr_t>(particleDraw.batch->system);
        entry.sub = u32(particleDraw.batch->emitter - particleDraw.batch->system->emitters.data());
        entries.push_back(entry);
    }

    for (const TrailDraw& trailDraw : trailDraws) {
        Entry entry{nullptr, nullptr, &trailDraw, nullptr, nullptr, trailDraw.zList};
        entry.centre = trailDraw.center;
        entries.push_back(entry);
    }

    for (const EffectDraw& effectDraw : effectDraws) {
        Entry entry{nullptr, nullptr, nullptr, &effectDraw, nullptr, effectDraw.zList};
        entry.centre = effectDraw.center;
        entries.push_back(entry);
    }

    for (const GpuSpriteDraw& spriteDraw : spriteDraws) {
        Entry entry{nullptr, nullptr, nullptr, nullptr, &spriteDraw, spriteDraw.zList};
        entry.centre = spriteDraw.center;
        entries.push_back(entry);
    }

    anySfx |= !spriteDraws.empty();  // USE_DEPTH_TRANSPARENCY reads the opaque depth
    {
        // 0x4A9F40: an item (all its draws) is one entry of the list, keyed by 0x4D10D0 from its centre's
        // view depth (2 x far - depth for this back-to-front list) and its ZList; the keys go through
        // 0x4A6BA0. An item's draws stay together, in their own order (0x480EF0).
        const f32 translation = -Gear::dot(camera.position, forward);
        std::vector<std::vector<size_t>> items;
        std::unordered_map<u64, size_t> itemOf;

        for (size_t i = 0; i < entries.size(); i++) {
            if (!entries[i].group) {
                items.push_back({i});
                continue;
            }

            auto [at, fresh] = itemOf.try_emplace(entries[i].group, items.size());
            if (fresh) items.emplace_back();
            items[at->second].push_back(i);
        }

        // The items in the order the view collected them (0x47D820: the traversal's sectors, each sector's array by
        // view distance), which the sort leaves among equal keys. The items the arrays don't hold keep their places
        // (deviations.md T312 (1)). On since 2026-11-24 (it was off while the Safe House monitors' flip was taken
        // for its effect; that flip was the SelfIllum picture's list, render_order.md 7 (1)); ZD_LIST_COLLECTION_ORDER=e
        // brings back the engine's own order (the scene's draws, then the run-time items).
        static const bool sectorOrder = !(Gear::switchGet("ZD_LIST_COLLECTION_ORDER") &&
                                          std::strchr(Gear::switchGet("ZD_LIST_COLLECTION_ORDER"), 'e'));
        if (sectorOrder) {
            std::vector<u64> ranks(items.size(), LyN::K3D::kNoCollectionRank);
            for (size_t itemIndex = 0; itemIndex < items.size(); itemIndex++) {
                const Entry& firstEntry = entries[items[itemIndex].front()];
                if (firstEntry.item) {
                    ranks[itemIndex] = collectionRank(*firstEntry.item);
                } else if (firstEntry.particles && firstEntry.particles->gpu) {
                    ranks[itemIndex] =
                        collectionRank(*firstEntry.particles->batch->system, firstEntry.particles->gpu->sectors);
                }
            }

            std::vector<std::vector<size_t>> collected;
            collected.reserve(items.size());
            for (u32 itemIndex : LyN::K3D::collectionOrder(ranks)) collected.push_back(std::move(items[itemIndex]));
            items = std::move(collected);
        }

        std::vector<u32> keys(items.size());
        for (size_t itemIndex = 0; itemIndex < items.size(); itemIndex++) {
            std::stable_sort(items[itemIndex].begin(), items[itemIndex].end(),
                             [&](size_t left, size_t right) { return entries[left].sub < entries[right].sub; });
            const Entry& first = entries[items[itemIndex].front()];
            const f32 depth = LyN::K3D::renderListDepth(first.centre, forward, translation, false, 0);
            keys[itemIndex] = LyN::K3D::renderListKey(clipFar * 2.0f - depth, first.zList);
            for (size_t i : items[itemIndex]) {
                entries[i].key = keys[itemIndex];
                entries[i].depth = depth;
            }
        }

        // 0x4A93C0 puts every item its flags name in the list, whatever it draws this frame: a particle system with
        // no live particle is one of the entries 0x4A6BA0 counts, and sorts among the rest (it draws nothing)
        for (const LyN::Particles::ParticleSystem* system : idleParticleItems(particleDraws, meshBlend)) {
            const f32 depth =
                LyN::K3D::renderListDepth(LyN::Particles::itemCentre(*system), forward, translation, false, 0);
            keys.push_back(LyN::K3D::renderListKey(clipFar * 2.0f - depth, system->zList));
        }

        if (Gear::switchGet("ZD_LOG_FORWARD")) {
            Gear::traceWrite(Gear::Channel::ForwardList, "forward sort: %zu items to 0x4A6BA0 (%zu draw nothing), %s\n",
                             keys.size(), keys.size() - items.size(),
                             keys.size() < 2    ? "no sort"
                             : keys.size() < 60 ? "exchange sort"
                                                : "radix sort");
        }

        std::vector<Entry> sorted;
        sorted.reserve(entries.size());
        static const bool collectionOrder = Gear::switchGet("ZD_LIST_COLLECTION_ORDER") &&
                                            std::strchr(Gear::switchGet("ZD_LIST_COLLECTION_ORDER"), 'f');

        // diagnostic: this engine's old order, a stable sort of the draws by ZList and exact depth
        if (collectionOrder) {
            std::stable_sort(entries.begin(), entries.end(), [](const Entry& left, const Entry& right) {
                return left.zList != right.zList ? left.zList < right.zList : left.depth > right.depth;
            });
        } else {
            for (u32 itemIndex : LyN::K3D::renderListSort(keys)) {
                if (itemIndex >= items.size()) continue;  // an item with nothing to draw this frame

                for (size_t i : items[itemIndex]) {
                    sorted.push_back(entries[i]);
                }
            }

            entries = std::move(sorted);
        }
    }

    if (entries.empty() && !shaftsThisFrame) return;
    static const bool logForward = Gear::switchGet("ZD_LOG_FORWARD") != nullptr;
    if (logForward) {  // the sorted transparency list, in draw order (diagnostic)
        Gear::traceWrite(Gear::Channel::ForwardList,
                         "forward list: %zu entries, in draw order (zList, view depth of the bounding centre)\n",
                         entries.size());
        auto nameOf = [this](u32 key) { return library ? library->nameOf(key) : std::string(); };
        for (const Entry& entry : entries) {
            std::string what;
            if (entry.item) {
                const GpuMaterial& material = *entry.item->material;
                what = Gear::format("%s %s layer %d ", nameOf(entry.item->objectKey).c_str(),
                                    nameOf(entry.item->mtaKey).c_str(), entry.item->layer);
                what += material.sfx ? Gear::format("SplashRabbids blend %u", material.sfx->p.blendMode)
                                     : Gear::format("BasicRabbids blend %u", material.blendMode);
            } else if (entry.particles) {
                const LyN::Particles::ParticleBatch& batch = *entry.particles->batch;
                what = Gear::format("particles %s %s", nameOf(batch.system->objectKey).c_str(),
                                    nameOf(batch.emitter->element.pamKey).c_str());
            } else if (entry.trail) {
                what = "trail";
            } else if (entry.effect) {
                what = "effect";
            } else {
                what = "GPU sprites";
            }

            Gear::traceWrite(Gear::Channel::ForwardList, "  z%u depth %8.2f key %08X item %llx.%u  %s\n",
                             unsigned(entry.zList), entry.depth, entry.key, (unsigned long long)entry.group, entry.sub,
                             what.c_str());
        }
    }

    if (anySfx) {  // GBufferZRead's depth, before any forward draw writes depth
        id<MTLBlitCommandEncoder> blitEncoder = beginBlit(commandBuffer, "forward: opaque depth copy");
        [blitEncoder copyFromTexture:zReadRT toTexture:sceneDepthRT];
        postDepth = sceneDepthRT;
        [blitEncoder endEncoding];
    }

    const bool viewFog = frameUniforms.worldFogRange[1] > 0;
    bool copyCleared = false;
    id<MTLRenderCommandEncoder> encoder = nil;

    auto begin = [&](id<MTLTexture> target, MTLLoadAction load) {
        MTLRenderPassDescriptor* passDescriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        passDescriptor.colorAttachments[0].texture = target;
        passDescriptor.colorAttachments[0].loadAction = load;
        passDescriptor.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        passDescriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        passDescriptor.depthAttachment.texture = depthRT;
        passDescriptor.depthAttachment.loadAction = MTLLoadActionLoad;
        passDescriptor.depthAttachment.storeAction = MTLStoreActionStore;  // the post chain reads depth
        encoder = beginPass(commandBuffer, passDescriptor, target == hdrRT ? "forward" : "forward: refraction copy");
        EncoderState& state = EncoderState::of(encoder);
        state.cullMode(MTLCullModeNone);
        [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:kFrameUniformsSlot];
        [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:kFrameUniformsSlot];
        state.vertexBuffer(frameLights, 0, kLightsSlot);
        state.fragmentSampler(sampler, 0);
        state.fragmentSampler(clampSampler, 1);  // samp_BackBufferCopy (mgr+0x141C, bilinear)
        state.fragmentTexture(sceneDepthRT, kSceneDepthTextureSlot);

        // samp_SmogBuffer (sampler 12, 0x4BE060): the smog volumes' buffer, read by the draws that keep USE_SMOG
        // (rabbids/smog.hlsli applySmog); a frame without smog binds a placeholder the shaders don't read
        state.fragmentTexture(frameUniforms.smog[2] > 0 ? smogRT : white, kSmogTextureSlot);
    };

    begin(hdrRT, MTLLoadActionLoad);

    // The encoder's remembered state (a new pass, `begin`, is a new encoder: the cache starts empty)
    auto st = [&]() -> EncoderState& { return EncoderState::of(encoder); };

    // The list's depth state for a draw (0x5A6200): the pass's state 1 (LESSEQUAL, no writes, 0x4C96C0) for a
    // draw record whose mask has 0x4000, else its state 0 (compares ALWAYS, no writes)
    auto depthStateOf = [&](const DrawItem* draw) { return draw && !draw->depthTest ? depthAlways : depthDecal; };
    for (const Entry& entry : entries) {
        if (entry.sprites) {
            // A GPU sprite pack (0x548960): its sprites as quads, 6 vertices each (the device's
            // extrusion corners and quad indices, 0x481F00), with the list's depth state
            if (debug.noParticles) continue;
            const GpuSpriteDraw& spriteDraw = *entry.sprites;
            st().depthStencil(depthDecal);
            st().pipeline(gpuSpritePass[spriteDraw.blend]);
            st().vertexBuffer(spriteVertices, spriteDraw.first * sizeof(LyN::K3D::SpriteRecord), 0);
            [encoder setVertexBytes:&spriteDraw.uniforms length:sizeof(spriteDraw.uniforms) atIndex:kDrawUniformsSlot];
            [encoder setFragmentBytes:&spriteDraw.uniforms
                               length:sizeof(spriteDraw.uniforms)
                              atIndex:kDrawUniformsSlot];
            st().fragmentTexture(spriteDraw.diffuse ? spriteDraw.diffuse : white, 0);
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle
                        vertexStart:0
                        vertexCount:spriteDraw.count * kVerticesPerSprite];
            stats.drawCalls++;

            continue;
        }

        if (entry.trail) {
            if (debug.noSfx) continue;
            st().depthStencil(depthDecal);
            st().pipeline(trailPass);
            st().vertexBuffer(trailVertices, 0, 0);
            [encoder setVertexBytes:&entry.trail->uniforms
                             length:sizeof(entry.trail->uniforms)
                            atIndex:kDrawUniformsSlot];
            st().fragmentTexture(entry.trail->diffuse ? entry.trail->diffuse : white, 0);
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle
                        vertexStart:entry.trail->first
                        vertexCount:entry.trail->count];
            stats.drawCalls++;

            continue;
        }

        if (entry.effect) {
            if (debug.noSfx) continue;
            const SfxMaterial& material = *entry.effect->material->sfx;
            const ForwardLights lights =
                material.lit ? pickForwardLights(entry.effect->center, 1.0f, kAllLightMasks) : ForwardLights{};
            const SfxUniforms uniforms = sfxUniforms(material, entry.effect->uniforms, lights, viewFog);

            st().depthStencil(depthDecal);
            st().pipeline(psfxForward[std::min(material.p.blendMode, 4u)]);  // the last forward blend mode, 4
            bindSfx(encoder, material, uniforms, nil, nil);
            st().vertexBuffer(effectVertices, 0, 0);
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle
                        vertexStart:entry.effect->first
                        vertexCount:entry.effect->count];
            stats.drawCalls++;

            continue;
        }

        if (entry.item && entry.item->material->projector) {  // a run-time item's Projector layer
            drawProjector(encoder, *entry.item, camera, stats);

            // (it sets the pipeline, depth state and textures on the encoder itself: Projectors.mm)
            st().forgetPipeline();
            st().forgetFragmentBindings();
            st().forgetVertexBuffers(kSkinVertexSlots);

            continue;
        }

        if (entry.item && !entry.item->material->sfx) {  // BasicRabbids, VertexTransparency, SelfIllum
            st().depthStencil(depthStateOf(entry.item));  // the list's default (0x4C96C0): LESSEQUAL, no depth writes

            // (a run-time item's skinned layer through FW_vs_Main_Skinning, visual_items.mm)
            const u32 blendMode = entry.item->material->blendMode;
            const GpuMaterial& material = *entry.item->material;
            st().pipeline(material.selfIllum ? selfIllumPass
                          : material.vertexTransparency
                              ? (material.vertexNoLighting ? vertexNoLightingPass : vertexTransparencyPass)
                              : (entry.item->palette ? forwardBasicSkinned[blendMode] : forwardBasic[blendMode]));
            DrawItem draw = *entry.item;
            if (material.vertexTransparency && !material.vertexNoLighting) {
                setForwardLights(draw.uniforms, pickForwardLightsFor(draw), false);
            } else if (litForward(draw)) {
                setForwardLights(draw.uniforms, pickForwardLightsFor(draw),
                                 draw.material->forwardFlags & LyN::K3D::BasicRabbidsFlags::kBoxEnv);
            }

            // BOX_ENV0/1
            for (int k = 0; k < kBoxEnvCount; k++) {
                st().fragmentTexture(forwardEnvMap(draw.uniforms.forwardCounts[kBoxEnvCountIndex + k]),
                                     kBoxEnvTextureSlot + k);
            }

            // a run-time item's: its depth range and its skinning (drawVisualItem); the scene's
            // draws have neither
            drawVisualItem(encoder, draw, stats, true, u32(hdrRT.width), u32(hdrRT.height));
            continue;
        }

        if (entry.item ? debug.noSfx : debug.noParticles) continue;
        const SfxMaterial& material = entry.item ? *entry.item->material->sfx : *entry.particles->material->sfx;
        ForwardLights lights;
        if (material.lit && entry.item) lights = pickForwardLightsFor(*entry.item);

        // the system's mask isn't traced
        if (material.lit && entry.particles) {
            lights = pickForwardLights(entry.particles->batch->center, entry.particles->gpu->radius, kAllLightMasks);
        }

        SfxUniforms uniforms =
            entry.item ? sfxUniforms(material, entry.item->uniforms, lights, viewFog, precompFactor(*entry.item))
                       : sfxUniforms(material, entry.particles->gpu->uniforms, lights, viewFog);

        if (entry.item && entry.item->matAnim) {
            // A material animation instance's layer: f4_Curves from its own clock (its update,
            // 0x503580) and f4_Color.w (+0x7C) instead of the material's
            std::copy(entry.item->matAnim->curves, entry.item->matAnim->curves + kVec4Floats, uniforms.curves);
            uniforms.color[3] = entry.item->matAnim->colorAlpha;
        }

        id<MTLTexture> lightmap = entry.item ? entry.item->lightmap : nil;
        auto draw = [&]() {
            if (entry.item) {
                // A run-time item's: its depth range and its skinning, as drawVisualItem
                const DrawItem& item = *entry.item;
                if (item.maxZ < 1.0f) {
                    [encoder setViewport:(MTLViewport){0, 0, double(hdrRT.width), double(hdrRT.height), 0,
                                                       double(item.maxZ)}];
                }

                if (item.palette) {
                    st().vertexBuffer(item.mesh->blend, 0, kSkinBlendSlot);
                    st().vertexBuffer(item.palette, 0, kSkinPaletteSlot);
                }

                drawIndexedCached(encoder, item, stats);
                if (item.maxZ < 1.0f) {
                    [encoder setViewport:(MTLViewport){0, 0, double(hdrRT.width), double(hdrRT.height), 0, 1}];
                }
            } else {
                drawParticles(encoder, *entry.particles, particleVertices, stats);
            }
        };

        if (material.refraction) {
            // tech_BackBufferCopy into the copy target, then the object over the scene.
            [encoder endEncoding];
            begin(copyRT, copyCleared ? MTLLoadActionLoad : MTLLoadActionClear);
            copyCleared = true;
            st().pipeline(entry.item ? sfxCopy : psfxCopy);
            st().depthStencil(depthLessEqualWrite);
            bindSfx(encoder, material, uniforms, lightmap, hdrRT);
            draw();
            [encoder endEncoding];
            begin(hdrRT, MTLLoadActionLoad);
            if (material.onlyRefract) {
                st().pipeline(entry.item ? sfxOnlyRefract : psfxOnlyRefract);
            } else {
                st().pipeline(entry.item ? sfxForward[0] : psfxForward[0]);
            }

            st().depthStencil(depthStateOf(entry.item));
            bindSfx(encoder, material, uniforms, lightmap, copyRT);
            draw();
            continue;
        }

        const u32 blendMode = std::min(material.p.blendMode, 4u);  // the last forward blend mode, 4
        st().pipeline(entry.item ? (entry.item->palette ? sfxForwardSkinned[blendMode] : sfxForward[blendMode])
                                 : psfxForward[blendMode]);
        st().depthStencil(depthStateOf(entry.item));  // the list's default: LESSEQUAL, no depth writes
        bindSfx(encoder, material, uniforms, lightmap, nil);
        draw();
    }

    // The shafts' render instance, appended after the sort so it draws last (0x4C8DC0)
    if (shaftsThisFrame) {
        st().pipeline(shaftComposite);
        st().depthStencil(depthAlways);
        st().fragmentTexture(shaftRT, 0);
        st().fragmentSampler(clampSampler, 0);
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }

    [encoder endEncoding];
}

}  // namespace Host::Render
