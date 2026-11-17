// The forward pass (the transparency list): BasicRabbids and SplashRabbids draws, their forward
// lights and the refraction copies.
#include "Render/Metal/renderer_impl.h"
#include "Render/Metal/Device.h"

#include <unordered_map>

#include "K3D/WorldVisuals.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Render {

// A SplashRabbids draw's constants: the material's, this frame's clocks, the instance's.
// A forward BasicRabbids draw with vertex lights (DIFFUSE_LIGHTING or SPECULAR_LIGHTING).
bool Renderer::Impl::litForward(const DrawItem& d) {
    namespace F = LyN::K3D::BasicRabbidsFlags;
    return d.material->forwardFlags & (F::kDiffuseLighting | F::kSpecularLighting);
}

// A forward BasicRabbids draw's lights and cube maps; the key builder masks BOX_ENV0/1 out
// without the flag.
void Renderer::Impl::setForwardLights(DrawUniforms& u, const ForwardLights& fl, bool boxEnv) {
    std::copy(fl.index, fl.index + 12, u.forwardLights);
    u.forwardCounts[0] = fl.omni;
    u.forwardCounts[1] = fl.spot;
    u.forwardCounts[2] = boxEnv ? fl.env[0] : 0;
    u.forwardCounts[3] = boxEnv ? fl.env[1] : 0;
}

SfxUniforms Renderer::Impl::sfxUniforms(const SfxMaterial& m, const DrawUniforms& du, const ForwardLights& fl,
                                        bool viewFog, f32 precomp) const {
    SfxUniforms u{};
    std::copy(du.model, du.model + 16, u.model);
    worldViewProj(du.model, u.modelViewProj);
    std::copy(m.curvesNow, m.curvesNow + 4, u.curves);
    std::copy(m.anim, m.anim + 4, u.anim);
    std::copy(m.noiseSpeed, m.noiseSpeed + 4, u.noiseSpeed);
    std::copy(m.noiseIntensity, m.noiseIntensity + 4, u.noiseIntensity);
    std::copy(m.noiseScale, m.noiseScale + 4, u.noiseScale);
    std::copy(m.animLines, m.animLines + 4, u.animLines);
    std::copy(m.fades, m.fades + 4, u.fades);
    std::copy(&m.curveTables[0][0], &m.curveTables[0][0] + 48, &u.curveTables[0][0]);
    std::copy(&m.uvMat[0][0], &m.uvMat[0][0] + 24, &u.uvMat[0][0]);

    // A planar mapper with the world gizmo (0x5A51E0 case 3) takes the draw's world matrix
    // (0x5A7E40 passes the render instance to 0x5A49D0), so its UVs follow world space.
    for (int i = 0; i < 3; i++)
        if (m.p.uv[i].planarWorld()) LyN::K3D::planarWorldGizmo(du.model, &u.uvMat[2 * i][0]);
    std::copy(&m.params[0][0], &m.params[0][0] + 8, &u.params[0][0]);
    std::copy(m.color, m.color + 4, u.color);
    std::copy(m.refractParam, m.refractParam + 4, u.refractParam);
    std::copy(du.instanceColor, du.instanceColor + 4, u.instanceColor);
    const bool gbuffer = m.p.blendMode == 0;
    u.features[0] = m.features;

    // USE_FOG: the material allows it and the view has fog on (0x4C96C0)
    if (!gbuffer && viewFog && (m.p.flags & LyN::K3D::SplashFlags::kFog)) u.features[0] |= Sfx::kFog;

    // USE_SMOG: the layer allows it (0x5017C0, flag 4), and the pass keeps it while the smog buffer
    // exists (0x4C96C0: the shader reads FrameUniforms.smog.z)
    if (!gbuffer && (m.p.flags & LyN::K3D::SplashFlags::kSmog)) u.features[3] = Sfx::kSmog;

    // The fog colour follows the draw's blend state (0x5AFA10: its bits 26-28, set by the 5th
    // argument of 0x5AAFE0): 1 (black) for the additive states 0x27 / 0x28, 0 (the settings'
    // colour) for blend state 0, which a refracting draw uses even in blend mode 3 (0x5017C0)
    if ((m.p.blendMode == 3 || m.p.blendMode == 4) && !m.refraction) u.features[0] |= Sfx::kFogToBlack;

    // Precomputed lighting only for the G-buffer and lit forward draws (USE_SH is masked out
    // of unlit ones).
    if (gbuffer || m.lit) {
        u.features[1] = du.params[0] > 0 ? 1 : 0;
        std::copy(du.sh, du.sh + 16, u.sh);
        std::copy(du.lmScale, du.lmScale + 4, u.lmScale);
        std::copy(du.lmOffset, du.lmOffset + 4, u.lmOffset);
        if (precomp != 1.0f) {  // 0x5AF630
            for (f32& c : u.sh) c *= precomp;
            for (int i = 0; i < 3; i++) u.lmScale[i] *= precomp, u.lmOffset[i] *= precomp;
        }
    }

    u.features[2] = du.features2[0] & 1;  // the mesh has vertex colours
    std::copy(fl.index, fl.index + 12, u.lights);
    u.lightCounts[0] = fl.omni, u.lightCounts[1] = fl.spot, u.lightCounts[2] = fl.env[0], u.lightCounts[3] = fl.env[1];
    return u;
}

// Binds a SplashRabbids draw's constants and textures. `copy` is what samp_BackBufferCopy
// reads (the copy target, or the scene for tech_BackBufferCopy).
void Renderer::Impl::bindSfx(id<MTLRenderCommandEncoder> enc, const SfxMaterial& m, const SfxUniforms& u,
                             id<MTLTexture> lightmap, id<MTLTexture> copy) {
    [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
    [enc setFragmentBytes:&u length:sizeof(u) atIndex:2];
    id<MTLTexture> tex[7] = {
        m.diffuse, m.normal, m.encoded, m.refract1, m.refract2, copy ? copy : white, lightmap ? lightmap : white};
    EncoderState& state = EncoderState::of(enc);
    for (int i = 0; i < 7; i++) state.fragmentTexture(tex[i], i);

    // The diffuse's own address modes (0x54D430; the one shipped user is the burner halo's mirrored arc,
    // VFX_Fire_GazFlameHalo_01_DA): every draw sets its state, as the next draw may not have one
    state.fragmentSampler(m.diffuseSampler ? m.diffuseSampler : sampler, 0);
    for (int k = 0; k < 2; k++) state.fragmentTexture(forwardEnvMap(u.lightCounts[2 + k]), 8 + k);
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
// Projector layers with projections (projector_material.mm).
void Renderer::Impl::encodeForward(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Camera& cam,
                                   const Frustum& frustum, id<MTLBuffer> frameLights,
                                   const std::vector<DrawItem>& meshBlend,
                                   const std::vector<ParticleDraw>& particleDraws, id<MTLBuffer> particleVertices,
                                   const std::vector<TrailDraw>& trailDraws, id<MTLBuffer> trailVertices,
                                   const std::vector<EffectDraw>& effectDraws, id<MTLBuffer> effectVertices,
                                   const std::vector<GpuSpriteDraw>& spriteDraws, id<MTLBuffer> spriteVertices,
                                   FrameStats& stats) {
    frameBuffers.attach(shFrameStamp, cb);  // the buffers this frame made are free again once it completes

    struct Entry {
        const DrawItem* item;
        const ParticleDraw* particles;
        const TrailDraw* trail;
        const EffectDraw* effect;
        const GpuSpriteDraw* sprites;
        u8 zList;
        f32 depth = 0;      // the view depth of its item's centre (logged)
        u32 key = 0;        // 0x4D10D0 of its item
        u64 group = 0;      // its render item: 0 alone, else an instance's or a particle system's draws
        u32 sub = 0;        // its place in its item: a particle system draws its emitters in order
        Gear::Vec3 centre;  // its item's centre
    };

    const Gear::Vec3 forward = cam.forward();
    postDepth = zReadRT;  // GBufferZRead's, until a forward draw may write depth
    std::vector<Entry> entries;
    entries.reserve(blend.size() + particleDraws.size() + trailDraws.size() + effectDraws.size());
    bool anySfx = !particleDraws.empty() || !effectDraws.empty();

    // The entries in the order this engine collects them (the exe's, 0x4A93C0, is the sector
    // traversal's: deviations.md T312); each is a part or layer of a render item
    constexpr u64 kInstance = 1ull << 62, kSystem = 2ull << 62, kMeshItem = 3ull << 62;
    const std::vector<DrawItem>* lists[3] = {&blend, &meshBlend, &itemBlend};
    for (const std::vector<DrawItem>* list : lists) {
        for (const DrawItem& d : *list) {
            if (!visible(frustum, d)) continue;
            Entry e{&d, nullptr, nullptr, nullptr, nullptr, d.zList};
            e.centre = d.center;

            // a mesh particle: its emitter's mesh item (0x490470), a child of its system's item (0x4DCAA0)
            if (d.system) {
                const LyN::Particles::Emitter& emitter = d.system->emitters[d.emitterIndex];
                e.group = kMeshItem | (u64(reinterpret_cast<uintptr_t>(&emitter)) << 8) | d.meshItem;
                e.centre =
                    LyN::Particles::meshItemCentre(*d.system, emitter);  // its volume through its matrix (0x4D10D0)
                e.zList = d.system->zList;                           // copied from the system's item (0x490850)
            } else if (d.item) {
                e.group = kInstance | d.item;
            }

            entries.push_back(e);
            anySfx |= d.material->sfx != nullptr;
        }
    }

    for (const ParticleDraw& p : particleDraws) {
        Entry e{nullptr, &p, nullptr, nullptr, nullptr, p.batch->system->zList};
        e.centre = LyN::Particles::itemCentre(*p.batch->system);  // its volume's centre through its matrix (0x4D10D0)
        e.group = kSystem | reinterpret_cast<uintptr_t>(p.batch->system);
        e.sub = u32(p.batch->emitter - p.batch->system->emitters.data());
        entries.push_back(e);
    }

    for (const TrailDraw& t : trailDraws) {
        Entry e{nullptr, nullptr, &t, nullptr, nullptr, t.zList};
        e.centre = t.center;
        entries.push_back(e);
    }

    for (const EffectDraw& ef : effectDraws) {
        Entry e{nullptr, nullptr, nullptr, &ef, nullptr, ef.zList};
        e.centre = ef.center;
        entries.push_back(e);
    }

    for (const GpuSpriteDraw& g : spriteDraws) {
        Entry e{nullptr, nullptr, nullptr, nullptr, &g, g.zList};
        e.centre = g.center;
        entries.push_back(e);
    }

    anySfx |= !spriteDraws.empty();  // USE_DEPTH_TRANSPARENCY reads the opaque depth
    {
        // 0x4A9F40: an item (all its draws) is one entry of the list, keyed by 0x4D10D0 from its centre's
        // view depth (2 x far - depth for this back-to-front list) and its ZList; the keys go through
        // 0x4A6BA0. An item's draws stay together, in their own order (0x480EF0).
        const f32 translation = -Gear::dot(cam.position, forward);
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

        std::vector<u32> keys(items.size());
        for (size_t g = 0; g < items.size(); g++) {
            std::stable_sort(items[g].begin(), items[g].end(),
                             [&](size_t a, size_t b) { return entries[a].sub < entries[b].sub; });
            const Entry& first = entries[items[g].front()];
            const f32 depth = LyN::K3D::renderListDepth(first.centre, forward, translation, false, 0);
            keys[g] = LyN::K3D::renderListKey(clipFar * 2.0f - depth, first.zList);
            for (size_t i : items[g]) {
                entries[i].key = keys[g];
                entries[i].depth = depth;
            }
        }

        std::vector<Entry> sorted;
        sorted.reserve(entries.size());
        static const bool collectionOrder = Gear::switchGet("ZD_LIST_COLLECTION_ORDER") &&
                                            std::strchr(Gear::switchGet("ZD_LIST_COLLECTION_ORDER"), 'f');

        // diagnostic: this engine's old order, a stable sort of the draws by ZList and exact depth
        if (collectionOrder) {
            std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
                return a.zList != b.zList ? a.zList < b.zList : a.depth > b.depth;
            });
        } else {
            for (u32 g : LyN::K3D::renderListSort(keys))
                for (size_t i : items[g]) sorted.push_back(entries[i]);
            entries = std::move(sorted);
        }
    }

    if (entries.empty() && !shaftsThisFrame) return;
    static const bool logForward = Gear::switchGet("ZD_LOG_FORWARD") != nullptr;
    if (logForward) {  // the sorted transparency list, in draw order (diagnostic)
        LOG_INFO("forward list: %zu entries, in draw order (zList, view depth of the bounding centre)", entries.size());
        auto nameOf = [this](u32 key) { return library ? library->nameOf(key) : std::string(); };
        for (const Entry& en : entries) {
            std::string what;
            if (en.item) {
                const GpuMaterial& m = *en.item->material;
                what = Gear::format("%s %s layer %d ", nameOf(en.item->objectKey).c_str(),
                                    nameOf(en.item->mtaKey).c_str(), en.item->layer);
                what += m.sfx ? Gear::format("SplashRabbids blend %u", m.sfx->p.blendMode)
                              : Gear::format("BasicRabbids blend %u", m.blendMode);
            } else if (en.particles) {
                const LyN::Particles::ParticleBatch& b = *en.particles->batch;
                what = Gear::format("particles %s %s", nameOf(b.system->objectKey).c_str(),
                                    nameOf(b.emitter->element.pamKey).c_str());
            } else if (en.trail) {
                what = "trail";
            } else if (en.effect) {
                what = "effect";
            } else {
                what = "GPU sprites";
            }

            LOG_INFO("  z%u depth %8.2f key %08X item %llx.%u  %s", unsigned(en.zList), en.depth, en.key,
                     (unsigned long long)en.group, en.sub, what.c_str());
        }
    }

    if (anySfx) {  // GBufferZRead's depth, before any forward draw writes depth
        id<MTLBlitCommandEncoder> be = beginBlit(cb, "forward: opaque depth copy");
        [be copyFromTexture:zReadRT toTexture:sceneDepthRT];
        postDepth = sceneDepthRT;
        [be endEncoding];
    }

    const bool viewFog = fu.worldFogRange[1] > 0;
    bool copyCleared = false;
    id<MTLRenderCommandEncoder> enc = nil;

    auto begin = [&](id<MTLTexture> target, MTLLoadAction load) {
        MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
        p.colorAttachments[0].texture = target;
        p.colorAttachments[0].loadAction = load;
        p.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
        p.colorAttachments[0].storeAction = MTLStoreActionStore;
        p.depthAttachment.texture = depthRT;
        p.depthAttachment.loadAction = MTLLoadActionLoad;
        p.depthAttachment.storeAction = MTLStoreActionStore;  // the post chain reads depth
        enc = beginPass(cb, p, target == hdrRT ? "forward" : "forward: refraction copy");
        EncoderState& state = EncoderState::of(enc);
        state.cullMode(MTLCullModeNone);
        [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        state.vertexBuffer(frameLights, 0, 3);
        state.fragmentSampler(sampler, 0);
        state.fragmentSampler(clampSampler, 1);  // samp_BackBufferCopy (mgr+0x141C, bilinear)
        state.fragmentTexture(sceneDepthRT, 7);

        // samp_SmogBuffer (sampler 12, 0x4BE060): the smog volumes' buffer, read by the draws that keep USE_SMOG
        // (rabbids/smog.h applySmog); a frame without smog binds a placeholder the shaders don't read
        state.fragmentTexture(fu.smog[2] > 0 ? smogRT : white, 12);
    };

    begin(hdrRT, MTLLoadActionLoad);

    // The list's depth state for a draw (0x5A6200): the pass's state 1 (LESSEQUAL, no writes, 0x4C96C0) for a
    // draw record whose mask has 0x4000, else its state 0 (compares ALWAYS, no writes)
    // The encoder's remembered state (a new pass, `begin`, is a new encoder: the cache starts empty)
    auto st = [&]() -> EncoderState& { return EncoderState::of(enc); };
    auto depthStateOf = [&](const DrawItem* d) { return d && !d->depthTest ? depthAlways : depthDecal; };
    for (const Entry& en : entries) {
        if (en.sprites) {
            // A GPU sprite pack (0x548960): its sprites as quads, 6 vertices each (the device's
            // extrusion corners and quad indices, 0x481F00), with the list's depth state
            if (debug.noParticles) continue;
            const GpuSpriteDraw& g = *en.sprites;
            st().depthStencil(depthDecal);
            st().pipeline(gpuSpritePass[g.blend]);
            st().vertexBuffer(spriteVertices, g.first * sizeof(LyN::K3D::SpriteRecord), 0);
            [enc setVertexBytes:&g.uniforms length:sizeof(g.uniforms) atIndex:2];
            [enc setFragmentBytes:&g.uniforms length:sizeof(g.uniforms) atIndex:2];
            st().fragmentTexture(g.diffuse ? g.diffuse : white, 0);
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:g.count * 6];
            stats.drawCalls++;

            continue;
        }

        if (en.trail) {
            if (debug.noSfx) continue;
            st().depthStencil(depthDecal);
            st().pipeline(trailPass);
            st().vertexBuffer(trailVertices, 0, 0);
            [enc setVertexBytes:&en.trail->uniforms length:sizeof(en.trail->uniforms) atIndex:2];
            st().fragmentTexture(en.trail->diffuse ? en.trail->diffuse : white, 0);
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:en.trail->first vertexCount:en.trail->count];
            stats.drawCalls++;

            continue;
        }

        if (en.effect) {
            if (debug.noSfx) continue;
            const SfxMaterial& m = *en.effect->material->sfx;
            const ForwardLights fl = m.lit ? pickForwardLights(en.effect->center, 1.0f, 0xFF) : ForwardLights{};
            const SfxUniforms u = sfxUniforms(m, en.effect->uniforms, fl, viewFog);

            st().depthStencil(depthDecal);
            st().pipeline(psfxForward[std::min(m.p.blendMode, 4u)]);
            bindSfx(enc, m, u, nil, nil);
            st().vertexBuffer(effectVertices, 0, 0);
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:en.effect->first vertexCount:en.effect->count];
            stats.drawCalls++;

            continue;
        }

        if (en.item && en.item->material->projector) {  // a run-time item's Projector layer
            drawProjector(enc, *en.item, cam, stats);

            // (it sets the pipeline, depth state and textures on the encoder itself: projector_material.mm)
            st().forgetPipeline();
            st().forgetFragmentBindings();
            st().forgetVertexBuffers(kSkinVertexSlots);

            continue;
        }

        if (en.item && !en.item->material->sfx) {  // BasicRabbids, VertexTransparency, SelfIllum
            st().depthStencil(depthStateOf(en.item));  // the list's default (0x4C96C0): LESSEQUAL, no depth writes

            // (a run-time item's skinned layer through FW_vs_Main_Skinning, visual_items.mm)
            const u32 b = en.item->material->blendMode;
            const GpuMaterial& mat = *en.item->material;
            st().pipeline(mat.selfIllum ? selfIllumPass
                          : mat.vertexTransparency
                              ? (mat.vertexNoLighting ? vertexNoLightingPass : vertexTransparencyPass)
                              : (en.item->palette ? forwardBasicSkinned[b] : forwardBasic[b]));
            DrawItem d = *en.item;
            if (mat.vertexTransparency && !mat.vertexNoLighting)
                setForwardLights(d.uniforms, pickForwardLightsFor(d), false);
            else if (litForward(d))
                setForwardLights(d.uniforms, pickForwardLightsFor(d),
                                 d.material->forwardFlags & LyN::K3D::BasicRabbidsFlags::kBoxEnv);

            // BOX_ENV0/1
            for (int k = 0; k < 2; k++) st().fragmentTexture(forwardEnvMap(d.uniforms.forwardCounts[2 + k]), 8 + k);

            // a run-time item's: its depth range and its skinning (drawVisualItem); the scene's
            // draws have neither
            drawVisualItem(enc, d, stats, true, u32(hdrRT.width), u32(hdrRT.height));
            continue;
        }

        if (en.item ? debug.noSfx : debug.noParticles) continue;
        const SfxMaterial& m = en.item ? *en.item->material->sfx : *en.particles->material->sfx;
        ForwardLights fl;
        if (m.lit && en.item) fl = pickForwardLightsFor(*en.item);

        // the system's mask isn't traced
        if (m.lit && en.particles) fl = pickForwardLights(en.particles->batch->center, en.particles->gpu->radius, 0xFF);
        SfxUniforms u = en.item ? sfxUniforms(m, en.item->uniforms, fl, viewFog, precompFactor(*en.item))
                                : sfxUniforms(m, en.particles->gpu->uniforms, fl, viewFog);
        if (en.item && en.item->matAnim) {
            // A material animation instance's layer: f4_Curves from its own clock (its update,
            // 0x503580) and f4_Color.w (+0x7C) instead of the material's
            std::copy(en.item->matAnim->curves, en.item->matAnim->curves + 4, u.curves);
            u.color[3] = en.item->matAnim->colorAlpha;
        }

        id<MTLTexture> lightmap = en.item ? en.item->lightmap : nil;
        auto draw = [&]() {
            if (en.item) {
                // A run-time item's: its depth range and its skinning, as drawVisualItem
                const DrawItem& d = *en.item;
                if (d.maxZ < 1.0f)
                    [enc setViewport:(MTLViewport){0, 0, double(hdrRT.width), double(hdrRT.height), 0, double(d.maxZ)}];
                if (d.palette) {
                    st().vertexBuffer(d.mesh->blend, 0, kSkinBlendSlot);
                    st().vertexBuffer(d.palette, 0, kSkinPaletteSlot);
                }

                drawIndexedCached(enc, d, stats);
                if (d.maxZ < 1.0f)
                    [enc setViewport:(MTLViewport){0, 0, double(hdrRT.width), double(hdrRT.height), 0, 1}];
            } else {
                drawParticles(enc, *en.particles, particleVertices, stats);
            }
        };

        if (m.refraction) {
            // tech_BackBufferCopy into the copy target, then the object over the scene.
            [enc endEncoding];
            begin(copyRT, copyCleared ? MTLLoadActionLoad : MTLLoadActionClear);
            copyCleared = true;
            st().pipeline(en.item ? sfxCopy : psfxCopy);
            st().depthStencil(depthLessEqualWrite);
            bindSfx(enc, m, u, lightmap, hdrRT);
            draw();
            [enc endEncoding];
            begin(hdrRT, MTLLoadActionLoad);
            if (m.onlyRefract) {
                st().pipeline(en.item ? sfxOnlyRefract : psfxOnlyRefract);
            } else {
                st().pipeline(en.item ? sfxForward[0] : psfxForward[0]);
            }

            st().depthStencil(depthStateOf(en.item));
            bindSfx(enc, m, u, lightmap, copyRT);
            draw();
            continue;
        }

        const u32 b = std::min(m.p.blendMode, 4u);
        st().pipeline(en.item ? (en.item->palette ? sfxForwardSkinned[b] : sfxForward[b]) : psfxForward[b]);
        st().depthStencil(depthStateOf(en.item));  // the list's default: LESSEQUAL, no depth writes
        bindSfx(enc, m, u, lightmap, nil);
        draw();
    }

    // The shafts' render instance, appended after the sort so it draws last (0x4C8DC0)
    if (shaftsThisFrame) {
        st().pipeline(shaftComposite);
        st().depthStencil(depthAlways);
        st().fragmentTexture(shaftRT, 0);
        st().fragmentSampler(clampSampler, 0);
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }

    [enc endEncoding];
}

}  // namespace Host::Render
