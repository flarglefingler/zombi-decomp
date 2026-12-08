// The effects the renderer draws from vertex data it rebuilds every frame, the Metal half: the frame's vertex buffers
// that the CPU half's arrays are copied into (buildParticles, buildTrails, buildEffects, buildGpuSprites), the index
// buffer all particle quads share, and the draw of a particle batch (drawParticles). What goes into them, and which
// draws there are, is Render/Particles/Particles.cpp (plain C++).
// Specs: docs/formats/gpu_sprite.md, docs/formats/vfx.md.
#include "Render/Metal/RendererImpl.h"

#include <algorithm>

#include "Render/Metal/Device.h"

namespace Host::Render {

namespace {

constexpr u32 kMinQuadIndexCapacity = 1024;  // [I] the index buffer's smallest size, in quads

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

// The particle systems' quads for this frame in a vertex buffer of the frame's own (and the index buffer that all
// quads share, made when a frame needs more quads than it holds)
id<MTLBuffer> Renderer::Impl::buildParticles(const Camera& camera,
                                             std::vector<LyN::Particles::ParticleVertex>& vertices,
                                             std::vector<LyN::Particles::ParticleBatch>& batches,
                                             std::vector<ParticleDraw>& draws,
                                             std::vector<ParticleDraw>& refractionDraws) {
    u32 maxQuads = 0;
    if (!collectParticleQuads(camera, vertices, batches, draws, refractionDraws, maxQuads)) return nil;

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

// The XMen trail's strips in a vertex buffer of the frame's own
id<MTLBuffer> Renderer::Impl::buildTrails(const Camera& camera, std::vector<TrailVertex>& vertices,
                                          std::vector<TrailDraw>& draws) {
    if (!collectTrails(camera, vertices, draws)) return nil;

    return frameBuffers.take(device, shFrameStamp, vertices.data(), vertices.size() * sizeof(TrailVertex));
}

// The line effects' quads in a vertex buffer of the frame's own
id<MTLBuffer> Renderer::Impl::buildEffects(const Camera& camera, std::vector<LyN::Particles::ParticleVertex>& vertices,
                                           std::vector<EffectDraw>& draws) {
    if (!collectEffects(camera, vertices, draws)) return nil;

    return frameBuffers.take(device, shFrameStamp, vertices.data(),
                             vertices.size() * sizeof(LyN::Particles::ParticleVertex));
}

// The GPU sprites' records in a vertex buffer of the frame's own
id<MTLBuffer> Renderer::Impl::buildGpuSprites(const Camera& camera, std::vector<LyN::K3D::SpriteRecord>& sprites,
                                              std::vector<GpuSpriteDraw>& draws, bool viewFog) {
    if (!collectGpuSprites(camera, sprites, draws, viewFog)) return nil;

    return frameBuffers.take(device, shFrameStamp, sprites.data(), sprites.size() * sizeof(LyN::K3D::SpriteRecord));
}

}  // namespace Host::Render
