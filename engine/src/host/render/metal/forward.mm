// The forward pass (the transparency list): BasicRabbids and SplashRabbids draws, their forward
// lights and the refraction copies.
#include "render/metal/renderer_impl.h"

namespace render {

// A SplashRabbids draw's constants: the material's, this frame's clocks, the instance's.
// A forward BasicRabbids draw with vertex lights (DIFFUSE_LIGHTING or SPECULAR_LIGHTING).
bool Renderer::Impl::litForward(const DrawItem& d) {
    namespace F = k3d::BasicRabbidsFlags;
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

SfxUniforms Renderer::Impl::sfxUniforms(const SfxMaterial& m, const DrawUniforms& du, const ForwardLights& fl, bool viewFog,
                                        f32 precomp) const {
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
        if (m.p.uv[i].planarWorld()) k3d::planarWorldGizmo(du.model, &u.uvMat[2 * i][0]);
    std::copy(&m.params[0][0], &m.params[0][0] + 8, &u.params[0][0]);
    std::copy(m.color, m.color + 4, u.color);
    std::copy(m.refractParam, m.refractParam + 4, u.refractParam);
    std::copy(du.instanceColor, du.instanceColor + 4, u.instanceColor);
    const bool gbuffer = m.p.blendMode == 0;
    u.features[0] = m.features;
    // USE_FOG: the material allows it and the view has fog on (0x4C96C0)
    if (!gbuffer && viewFog && (m.p.flags & k3d::SplashFlags::kFog)) u.features[0] |= Sfx::kFog;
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
void Renderer::Impl::bindSfx(id<MTLRenderCommandEncoder> enc, const SfxMaterial& m, const SfxUniforms& u, id<MTLTexture> lightmap,
                             id<MTLTexture> copy) {
    [enc setVertexBytes:&u length:sizeof(u) atIndex:2];
    [enc setFragmentBytes:&u length:sizeof(u) atIndex:2];
    id<MTLTexture> tex[7] = {m.diffuse, m.normal, m.encoded, m.refract1, m.refract2, copy ? copy : white, lightmap ? lightmap : white};
    for (int i = 0; i < 7; i++) [enc setFragmentTexture:tex[i] atIndex:i];
    for (int k = 0; k < 2; k++) [enc setFragmentTexture:forwardEnvMap(u.lightCounts[2 + k]) atIndex:8 + k];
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
void Renderer::Impl::encodeForward(id<MTLCommandBuffer> cb, const FrameUniforms& fu, const Camera& cam, const Frustum& frustum,
                                   id<MTLBuffer> frameLights, const std::vector<DrawItem>& meshBlend,
                                   const std::vector<ParticleDraw>& particleDraws, id<MTLBuffer> particleVertices,
                                   const std::vector<TrailDraw>& trailDraws, id<MTLBuffer> trailVertices,
                                   const std::vector<EffectDraw>& effectDraws, id<MTLBuffer> effectVertices,
                                   const std::vector<GpuSpriteDraw>& spriteDraws, id<MTLBuffer> spriteVertices,
                                   FrameStats& stats) {
    struct Entry {
        const DrawItem* item;
        const ParticleDraw* particles;
        const TrailDraw* trail;
        const EffectDraw* effect;
        const GpuSpriteDraw* sprites;
        u8 zList;
        f32 depth;  // view depth of the bounding centre
    };
    const core::Vec3 forward = cam.forward();
    auto viewDepth = [&](core::Vec3 p) { return core::dot(p - cam.position, forward); };
    postDepth = zReadRT;  // GBufferZRead's, until a forward draw may write depth
    std::vector<Entry> entries;
    entries.reserve(blend.size() + particleDraws.size() + trailDraws.size() + effectDraws.size());
    bool anySfx = !particleDraws.empty() || !effectDraws.empty();
    const std::vector<DrawItem>* lists[3] = {&blend, &meshBlend, &itemBlend};
    for (const std::vector<DrawItem>* list : lists) {
        for (const DrawItem& d : *list) {
            if (!visible(frustum, d)) continue;
            entries.push_back({&d, nullptr, nullptr, nullptr, nullptr, d.zList, viewDepth(d.center)});
            anySfx |= d.material->sfx != nullptr;
        }
    }
    for (const ParticleDraw& p : particleDraws)
        entries.push_back({nullptr, &p, nullptr, nullptr, nullptr, p.batch->system->zList, viewDepth(p.batch->center)});
    for (const TrailDraw& t : trailDraws)
        entries.push_back({nullptr, nullptr, &t, nullptr, nullptr, t.zList, viewDepth(t.center)});
    for (const EffectDraw& e : effectDraws)
        entries.push_back({nullptr, nullptr, nullptr, &e, nullptr, e.zList, viewDepth(e.center)});
    for (const GpuSpriteDraw& g : spriteDraws)
        entries.push_back({nullptr, nullptr, nullptr, nullptr, &g, g.zList, viewDepth(g.center)});
    anySfx |= !spriteDraws.empty();  // USE_DEPTH_TRANSPARENCY reads the opaque depth
    std::stable_sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return a.zList != b.zList ? a.zList < b.zList : a.depth > b.depth;
    });
    if (entries.empty() && !shaftsThisFrame) return;
    static const bool logForward = std::getenv("ZD_LOG_FORWARD") != nullptr;
    if (logForward) {  // the sorted transparency list, in draw order (diagnostic)
        LOG_INFO("forward list: %zu entries, in draw order (zList, view depth of the bounding centre)",
                 entries.size());
        auto nameOf = [this](u32 key) { return library ? library->nameOf(key) : std::string(); };
        for (const Entry& en : entries) {
            std::string what;
            if (en.item) {
                const GpuMaterial& m = *en.item->material;
                what = core::format("%s %s layer %d ", nameOf(en.item->objectKey).c_str(),
                                    nameOf(en.item->mtaKey).c_str(), en.item->layer);
                what += m.sfx ? core::format("SplashRabbids blend %u", m.sfx->p.blendMode)
                              : core::format("BasicRabbids blend %u", m.blendMode);
            } else if (en.particles) {
                const vfx::ParticleBatch& b = *en.particles->batch;
                what = core::format("particles %s %s", nameOf(b.system->objectKey).c_str(),
                                    nameOf(b.emitter->element.pamKey).c_str());
            } else if (en.trail) {
                what = "trail";
            } else if (en.effect) {
                what = "effect";
            } else {
                what = "GPU sprites";
            }
            LOG_INFO("  z%u depth %8.2f  %s", unsigned(en.zList), en.depth, what.c_str());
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
        [enc setCullMode:MTLCullModeNone];
        [enc setVertexBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setVertexBuffer:frameLights offset:0 atIndex:3];
        [enc setFragmentSamplerState:sampler atIndex:0];
        [enc setFragmentSamplerState:clampSampler atIndex:1];  // samp_BackBufferCopy (mgr+0x141C, bilinear)
        [enc setFragmentTexture:sceneDepthRT atIndex:7];
    };
    begin(hdrRT, MTLLoadActionLoad);
    for (const Entry& en : entries) {
        if (en.sprites) {
            // A GPU sprite pack (0x548960): its sprites as quads, 6 vertices each (the device's
            // extrusion corners and quad indices, 0x481F00), with the list's depth state
            if (debug.noParticles) continue;
            const GpuSpriteDraw& g = *en.sprites;
            [enc setDepthStencilState:depthDecal];
            [enc setRenderPipelineState:gpuSpritePass[g.blend]];
            [enc setVertexBuffer:spriteVertices offset:g.first * sizeof(k3d::SpriteRecord) atIndex:0];
            [enc setVertexBytes:&g.uniforms length:sizeof(g.uniforms) atIndex:2];
            [enc setFragmentBytes:&g.uniforms length:sizeof(g.uniforms) atIndex:2];
            [enc setFragmentTexture:g.diffuse ? g.diffuse : white atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:g.count * 6];
            stats.drawCalls++;
            continue;
        }
        if (en.trail) {
            if (debug.noSfx) continue;
            [enc setDepthStencilState:depthDecal];
            [enc setRenderPipelineState:trailPass];
            [enc setVertexBuffer:trailVertices offset:0 atIndex:0];
            [enc setVertexBytes:&en.trail->uniforms length:sizeof(en.trail->uniforms) atIndex:2];
            [enc setFragmentTexture:en.trail->diffuse ? en.trail->diffuse : white atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:en.trail->first vertexCount:en.trail->count];
            stats.drawCalls++;
            continue;
        }
        if (en.effect) {
            if (debug.noSfx) continue;
            const SfxMaterial& m = *en.effect->material->sfx;
            const ForwardLights fl = m.lit ? pickForwardLights(en.effect->center, 1.0f, 0xFF) : ForwardLights{};
            const SfxUniforms u = sfxUniforms(m, en.effect->uniforms, fl, viewFog);
            [enc setDepthStencilState:depthDecal];
            [enc setRenderPipelineState:psfxForward[std::min(m.p.blendMode, 4u)]];
            bindSfx(enc, m, u, nil, nil);
            [enc setVertexBuffer:effectVertices offset:0 atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:en.effect->first vertexCount:en.effect->count];
            stats.drawCalls++;
            continue;
        }
        if (en.item && en.item->material->projector) {  // a run-time item's Projector layer
            drawProjector(enc, *en.item, cam, stats);
            continue;
        }
        if (en.item && !en.item->material->sfx) {  // BasicRabbids, VertexTransparency, SelfIllum
            [enc setDepthStencilState:depthDecal];  // the list's default (0x4C96C0): LESSEQUAL, no depth writes
            // (a run-time item's skinned layer through FW_vs_Main_Skinning, visual_items.mm)
            const u32 b = en.item->material->blendMode;
            const GpuMaterial& mat = *en.item->material;
            [enc setRenderPipelineState:mat.selfIllum ? selfIllumPass
                : mat.vertexTransparency ? (mat.vertexNoLighting ? vertexNoLightingPass : vertexTransparencyPass)
                : (en.item->palette ? forwardBasicSkinned[b] : forwardBasic[b])];
            DrawItem d = *en.item;
            if (mat.vertexTransparency && !mat.vertexNoLighting)
                setForwardLights(d.uniforms, pickForwardLights(d.center, d.bvRadius > 0 ? d.bvRadius : d.radius, d.lightMask), false);
            else if (litForward(d))
                setForwardLights(d.uniforms, pickForwardLights(d.center, d.bvRadius > 0 ? d.bvRadius : d.radius, d.lightMask),
                                 d.material->forwardFlags & k3d::BasicRabbidsFlags::kBoxEnv);
            for (int k = 0; k < 2; k++) [enc setFragmentTexture:forwardEnvMap(d.uniforms.forwardCounts[2 + k]) atIndex:8 + k];  // BOX_ENV0/1
            // a run-time item's: its depth range and its skinning (drawVisualItem); the scene's
            // draws have neither
            drawVisualItem(enc, d, stats, true, u32(hdrRT.width), u32(hdrRT.height));
            continue;
        }
        if (en.item ? debug.noSfx : debug.noParticles) continue;
        const SfxMaterial& m = en.item ? *en.item->material->sfx : *en.particles->material->sfx;
        ForwardLights fl;
        if (m.lit && en.item)
            fl = pickForwardLights(en.item->center, en.item->bvRadius > 0 ? en.item->bvRadius : en.item->radius, en.item->lightMask);
        if (m.lit && en.particles) fl = pickForwardLights(en.particles->batch->center, en.particles->gpu->radius, 0xFF);  // the system's mask isn't traced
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
                    [enc setVertexBuffer:d.mesh->blend offset:0 atIndex:5];  // include/OpGeom.h kSkinBlendBuffer
                    [enc setVertexBuffer:d.palette offset:0 atIndex:6];      // kSkinPaletteBuffer
                }
                drawIndexed(enc, d, stats);
                if (d.maxZ < 1.0f) [enc setViewport:(MTLViewport){0, 0, double(hdrRT.width), double(hdrRT.height), 0, 1}];
            } else {
                drawParticles(enc, *en.particles, particleVertices, stats);
            }
        };
        if (m.refraction) {
            // tech_BackBufferCopy into the copy target, then the object over the scene.
            [enc endEncoding];
            begin(copyRT, copyCleared ? MTLLoadActionLoad : MTLLoadActionClear);
            copyCleared = true;
            [enc setRenderPipelineState:en.item ? sfxCopy : psfxCopy];
            [enc setDepthStencilState:depthLessEqualWrite];
            bindSfx(enc, m, u, lightmap, hdrRT);
            draw();
            [enc endEncoding];
            begin(hdrRT, MTLLoadActionLoad);
            if (m.onlyRefract) {
                [enc setRenderPipelineState:en.item ? sfxOnlyRefract : psfxOnlyRefract];
            } else {
                [enc setRenderPipelineState:en.item ? sfxForward[0] : psfxForward[0]];
            }
            [enc setDepthStencilState:depthDecal];
            bindSfx(enc, m, u, lightmap, copyRT);
            draw();
            continue;
        }
        const u32 b = std::min(m.p.blendMode, 4u);
        [enc setRenderPipelineState:en.item ? (en.item->palette ? sfxForwardSkinned[b] : sfxForward[b]) : psfxForward[b]];
        [enc setDepthStencilState:depthDecal];  // the list's default: LESSEQUAL, no depth writes
        bindSfx(enc, m, u, lightmap, nil);
        draw();
    }
    // The shafts' render instance, appended after the sort so it draws last (0x4C8DC0)
    if (shaftsThisFrame) {
        [enc setRenderPipelineState:shaftComposite];
        [enc setDepthStencilState:depthAlways];
        [enc setFragmentTexture:shaftRT atIndex:0];
        [enc setFragmentSamplerState:clampSampler atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }
    [enc endEncoding];
}

}  // namespace render
