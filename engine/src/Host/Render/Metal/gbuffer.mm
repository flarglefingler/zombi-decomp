// The G-buffer draws (BasicRabbids and CrackDirt decals), also used by the other passes that draw
// scene items.
#include "Render/Metal/renderer_impl.h"
#include "Render/Metal/Device.h"

namespace Host::Render {

// D3D culls clockwise triangles (the back faces); Metal's front face is clockwise by default,
// so culling "front" keeps the outward faces
void Renderer::Impl::setCull(id<MTLRenderCommandEncoder> enc, const DrawItem& d) {
    EncoderState::of(enc).cullMode(d.cull == 0 ? MTLCullModeNone : d.cull == 1 ? MTLCullModeFront : MTLCullModeBack);
}

// For callers outside the encoder cache (renderer.mm's G-buffer pass, sun.mm, effects.mm, the pick and
// projector draws), which set textures and the skinning's vertex slots on the encoder themselves before
// this call: those slots are forgotten first (encoder_state.mm lists who sets what).
void Renderer::Impl::drawIndexed(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats) {
    EncoderState& state = EncoderState::of(enc);
    state.forgetFragmentBindings();
    state.forgetVertexBuffers(kSkinVertexSlots);
    drawIndexedCached(enc, d, stats);
}

// The same, for callers that set everything through EncoderState (forward.mm, shadows.mm)
void Renderer::Impl::drawIndexedCached(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats) {
    setCull(enc, d);
    EncoderState::of(enc).vertexBuffer(d.mesh->vertices, 0, 0);
    [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                    indexCount:d.part->indexCount
                     indexType:MTLIndexTypeUInt32
                   indexBuffer:d.mesh->indices
             indexBufferOffset:d.part->firstIndex * sizeof(u32)];
    stats.drawCalls++;
}

// Draws the items, skipping those whose bounding sphere is outside the frustum (if any).
void Renderer::Impl::drawItems(id<MTLRenderCommandEncoder> enc, const std::vector<DrawItem>& items, FrameStats& stats,
                               bool bindTextures, const Frustum* frustum) {
    for (const DrawItem& d : items) {
        if (frustum && !visible(*frustum, d)) continue;
        drawItem(enc, d, stats, bindTextures);
    }
}

void Renderer::Impl::drawItem(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats,
                              bool bindTextures) {
    setCull(enc, d);
    {
        EncoderState& state = EncoderState::of(enc);
        state.vertexBuffer(d.mesh->vertices, 0, 0);
        DrawUniforms u = d.uniforms;
        scalePrecomp(u, precompFactor(d));  // 0x5AF630
        worldViewProj(u.model, u.modelViewProj);
        u.uvScale[0] = u.uvScale[1] = 1;
        if (bindTextures) {
            const GpuMaterial& m = *d.material;
            u.params[1] = m.alphaThreshold;
            u.params[2] = m.uv1Params ? 1.0f : 0.0f;
            std::copy(m.diffuseMultiplier, m.diffuseMultiplier + 4, u.diffuseMultiplier);
            std::copy(m.rimParams, m.rimParams + 4, u.rimParams);
            std::copy(m.features, m.features + 4, u.features);
            if (m.selfIllum) {
                u.params[1] = m.selfIllumThreshold;
                u.features[2] = m.selfIllumMask;
                u.features[3] = m.selfIllumOpacityMask;
                std::copy(m.selfIllumMaskColor, m.selfIllumMaskColor + 4, u.decalDiffuse);
            }

            if (m.vertexTransparency) std::copy(m.vertexSelfIllum, m.vertexSelfIllum + 3, u.decalDiffuse);
            if (m.basicOpaque) {
                LyN::K3D::uvMatrix(m.basicUv, globalTime, &u.materialUv[0][0]);
                if (m.basicUv.planarWorld()) LyN::K3D::planarWorldGizmo(u.model, &u.materialUv[0][0]);
                u.features[0] = m.basicUv.planarProjected() ? 1 : 0;
                u.features[1] = m.basicXyzMapping ? 1 : 0;
            }

            // An RNM lightmap's weights come from the material's normal map whether the lighting normal uses it or not
            // (precompLighting.fxh USE_RNM; shaders/rabbids/basic.metal basicPrecomp): its mode travels in lmOffset.w
            if (u.lmScale[3] > 1.5f) u.lmOffset[3] = float(m.features[3]);

            // deviations.md #2: the PC G-buffer ignores normal maps; its forward pass doesn't
            if (!options.normalMaps && m.alpha != LyN::K3D::AlphaMode::Blend) u.features[3] = 0;
            u.forward[0] = m.forwardFlags;
            u.forward[1] =
                m.alpha == LyN::K3D::AlphaMode::Blend && (m.blendMode == 3 || m.blendMode == 4);  // fog to black
            u.features2[0] |= m.features2[0];
            for (int i = 1; i < 4; i++) u.features2[i] = m.features2[i];
            if (m.decal) {
                u.uvScale[0] = m.uvScale[0];
                u.uvScale[1] = m.uvScale[1];
                std::copy(m.decalDiffuse, m.decalDiffuse + 4, u.decalDiffuse);
                std::copy(m.decalSpecular, m.decalSpecular + 4, u.decalSpecular);
                std::copy(m.decalAlpha, m.decalAlpha + 4, u.decalAlpha);

                // f4_FadeNearFar_Env (0x4EFF50)
                f32 farD = m.fadeFar, nearD = m.fadeNear;
                if (farD - 0.001f - nearD < 0) nearD = farD - 0.001f;
                u.decalFade[0] = -1.0f / (farD * farD - nearD * nearD);
                u.decalFade[1] = -(u.decalFade[0] * farD * farD);
            }

            [enc setFragmentBytes:&u length:sizeof(DrawUniforms) atIndex:2];

            // Each texture is bound when the encoder doesn't already have it in that slot (a part of the same
            // material, or the same white, binds nothing)
            state.fragmentTexture(d.material->diffuse, 0);

            // The diffuse's own address modes (0x54D430), set for every draw: the next may not have any. Only the
            // default sampler is remembered: sun.mm sets it itself on its encoder, and a draw's own would then
            // be taken for the one that's bound
            if (d.material->diffuseSampler) {
                [enc setFragmentSamplerState:d.material->diffuseSampler atIndex:0];
                state.forgetFragmentSampler(0);
            } else {
                state.fragmentSampler(sampler, 0);
            }

            state.fragmentTexture(m.selfIllum ? (m.selfIllumMaskTexture ? m.selfIllumMaskTexture : white) : d.lightmap,
                                  1);
            state.fragmentTexture(d.material->uv1Params ? d.material->uv1Params : white, 2);
            state.fragmentTexture(d.material->rgbao ? d.material->rgbao : white, 3);
            state.fragmentTexture(d.material->normalMap ? d.material->normalMap : white, 4);
            state.fragmentTexture(d.lightmapRnm[0] ? d.lightmapRnm[0] : white, 5);  // RNM2, RNM3 (stages 10 and 11)
            state.fragmentTexture(d.lightmapRnm[1] ? d.lightmapRnm[1] : white, 6);
        }

        [enc setVertexBytes:&u length:sizeof(DrawUniforms) atIndex:2];
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                        indexCount:d.part->indexCount
                         indexType:MTLIndexTypeUInt32
                       indexBuffer:d.mesh->indices
                 indexBufferOffset:d.part->firstIndex * sizeof(u32)];
        stats.drawCalls++;
    }
}

}  // namespace Host::Render
