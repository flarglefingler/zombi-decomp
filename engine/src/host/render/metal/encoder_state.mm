// The render encoders' remembered bindings (encoder_state.h).
//
// Who sets state on the encoders that go through the cache, which is what the cache's correctness
// rests on (every set below is by a renderer file; none is the exe's, this is the host layer):
//
// - The G-buffer pass (renderer.mm, encodeScene) sets the pipeline, the depth-stencil state, the
//   stencil reference and vertex slot 3 itself, before its draws, and sampler 0 and the cull mode once
//   at the start of the pass, before any set through the cache; the draw functions (gbuffer.mm,
//   forward.mm's bindSfx, visual_items.mm) set only the textures, sampler 0, vertex slots 0, 5 and 6 and
//   the cull mode. Its SplashRabbids path sets slots 5 and 6 itself and calls drawIndexed, which forgets
//   them first (see there).
// - The sun's shadow map (sun.mm) sets sampler 0 to the default sampler before its alpha-tested
//   casters, and texture 0 before a SplashRabbids caster's drawIndexed. drawItem remembers no sampler but
//   the default (the other value sampler 0 can take is the diffuse's own address modes: gbuffer.mm), and
//   drawIndexed forgets the textures.
// - The refraction pass (effects.mm) sets textures 0 and 1 before each drawIndexed / drawParticles,
//   which forget them.
// - The forward pass (forward.mm) is this cache's own, but for drawProjector (projector_material.mm),
//   which sets the pipeline, depth state, textures 0 to 5 and vertex slots 5 and 6: the pass forgets
//   them after the call.
// - The pick pass (debug.mm) and the smog objects (renderer.mm) set a texture or the cull mode once before
//   any set through the cache.
// A new set of state outside the cache on one of these encoders goes through here, or forgets.

#include "render/metal/encoder_state.h"

#include <cstdlib>

namespace render {

namespace {

// ZD_NO_STATE_CACHE=1: every set goes through (to compare a frame with and without the cache)
bool disabled() {
    static const bool off = std::getenv("ZD_NO_STATE_CACHE") != nullptr;
    return off;
}

}  // namespace

EncoderState& EncoderState::of(id<MTLRenderCommandEncoder> enc) {
    static thread_local EncoderState current;
    if (current.encoder_ != enc) {
        current = EncoderState();
        current.encoder_ = enc;
    }
    return current;
}

void EncoderState::pipeline(id<MTLRenderPipelineState> state) {
    if (pipelineKnown_ && pipeline_ == state && !disabled()) return;
    [encoder_ setRenderPipelineState:state];
    pipeline_ = state;
    pipelineKnown_ = true;
}

void EncoderState::depthStencil(id<MTLDepthStencilState> state) {
    if (depthStencilKnown_ && depthStencil_ == state && !disabled()) return;
    [encoder_ setDepthStencilState:state];
    depthStencil_ = state;
    depthStencilKnown_ = true;
}

void EncoderState::cullMode(MTLCullMode mode) {
    if (cullKnown_ && cullMode_ == mode && !disabled()) return;
    [encoder_ setCullMode:mode];
    cullMode_ = mode;
    cullKnown_ = true;
}

void EncoderState::stencilReference(u32 value) {
    if (stencilKnown_ && stencilReference_ == value && !disabled()) return;
    [encoder_ setStencilReferenceValue:value];
    stencilReference_ = value;
    stencilKnown_ = true;
}

void EncoderState::fragmentTexture(id<MTLTexture> texture, NSUInteger index) {
    if (index >= kFragmentTextures) {
        [encoder_ setFragmentTexture:texture atIndex:index];
        return;
    }
    const u32 bit = 1u << index;
    if ((textureKnown_ & bit) && textures_[index] == texture && !disabled()) return;
    [encoder_ setFragmentTexture:texture atIndex:index];
    textures_[index] = texture;
    textureKnown_ |= bit;
}

void EncoderState::fragmentSampler(id<MTLSamplerState> sampler, NSUInteger index) {
    if (index >= kFragmentSamplers) {
        [encoder_ setFragmentSamplerState:sampler atIndex:index];
        return;
    }
    const u32 bit = 1u << index;
    if ((samplerKnown_ & bit) && samplers_[index] == sampler && !disabled()) return;
    [encoder_ setFragmentSamplerState:sampler atIndex:index];
    samplers_[index] = sampler;
    samplerKnown_ |= bit;
}

void EncoderState::vertexBuffer(id<MTLBuffer> buffer, NSUInteger offset, NSUInteger index) {
    if (index >= kVertexBuffers) {
        [encoder_ setVertexBuffer:buffer offset:offset atIndex:index];
        return;
    }
    const u32 bit = 1u << index;
    if ((bufferKnown_ & bit) && buffers_[index] == buffer && !disabled()) {
        if (offsets_[index] == offset) return;
        // The same buffer at another offset: Metal's own call for it, which doesn't rebind the buffer
        [encoder_ setVertexBufferOffset:offset atIndex:index];
        offsets_[index] = offset;
        return;
    }
    [encoder_ setVertexBuffer:buffer offset:offset atIndex:index];
    buffers_[index] = buffer;
    offsets_[index] = offset;
    bufferKnown_ |= bit;
}

void EncoderState::forgetFragmentBindings() {
    textureKnown_ = 0;
    samplerKnown_ = 0;
}

void EncoderState::forgetFragmentSampler(NSUInteger index) {
    if (index < kFragmentSamplers) samplerKnown_ &= ~(1u << index);
}

void EncoderState::forgetVertexBuffers(u32 slotMask) { bufferKnown_ &= ~slotMask; }

void EncoderState::forgetPipeline() {
    pipelineKnown_ = false;
    depthStencilKnown_ = false;
}

}  // namespace render
