// The G-buffer draws (BasicRabbids and CrackDirt decals), also used by the other passes that draw
// scene items.
#include "render/metal/renderer_impl.h"

namespace render {

// D3D culls clockwise triangles (the back faces); Metal's front face is clockwise by default,
// so culling "front" keeps the outward faces
void Renderer::Impl::setCull(id<MTLRenderCommandEncoder> enc, const DrawItem& d) {
    [enc setCullMode:d.cull == 0 ? MTLCullModeNone : d.cull == 1 ? MTLCullModeFront : MTLCullModeBack];
}

void Renderer::Impl::drawIndexed(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats) {
    setCull(enc, d);
    [enc setVertexBuffer:d.mesh->vertices offset:0 atIndex:0];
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

void Renderer::Impl::drawItem(id<MTLRenderCommandEncoder> enc, const DrawItem& d, FrameStats& stats, bool bindTextures) {
    setCull(enc, d);
    {
        [enc setVertexBuffer:d.mesh->vertices offset:0 atIndex:0];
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
            if (m.vertexTransparency)
                std::copy(m.vertexSelfIllum, m.vertexSelfIllum + 3, u.decalDiffuse);
            if (m.basicOpaque) {
                k3d::uvMatrix(m.basicUv, globalTime, &u.materialUv[0][0]);
                if (m.basicUv.planarWorld()) k3d::planarWorldGizmo(u.model, &u.materialUv[0][0]);
                u.features[0] = m.basicUv.planarProjected() ? 1 : 0;
                u.features[1] = m.basicXyzMapping ? 1 : 0;
            }
            // deviations.md #2: the PC G-buffer ignores normal maps; its forward pass doesn't
            if (!options.normalMaps && m.alpha != k3d::AlphaMode::Blend) u.features[3] = 0;
            u.forward[0] = m.forwardFlags;
            u.forward[1] = m.alpha == k3d::AlphaMode::Blend && (m.blendMode == 3 || m.blendMode == 4);  // fog to black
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
            [enc setFragmentTexture:d.material->diffuse atIndex:0];
            // The diffuse's own address modes (0x54D430), set for every draw: the next may not have any
            [enc setFragmentSamplerState:d.material->diffuseSampler ? d.material->diffuseSampler : sampler atIndex:0];
            [enc setFragmentTexture:m.selfIllum ? (m.selfIllumMaskTexture ? m.selfIllumMaskTexture : white) : d.lightmap atIndex:1];
            [enc setFragmentTexture:d.material->uv1Params ? d.material->uv1Params : white atIndex:2];
            [enc setFragmentTexture:d.material->rgbao ? d.material->rgbao : white atIndex:3];
            [enc setFragmentTexture:d.material->normalMap ? d.material->normalMap : white atIndex:4];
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

}  // namespace render
