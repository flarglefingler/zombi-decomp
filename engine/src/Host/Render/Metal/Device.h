#pragma once

// What a render command encoder was last given, so that setting the same value again is skipped
// (docs/performance_report.md, F4: 35 to 52 % of the texture binds, 45 to 60 % of the pipeline sets
// and 90 % of the depth-stencil sets of a frame set what the encoder already had). Metal keeps no
// such state for the caller to read; this remembers what the renderer's own sets said.
//
// Skipping a set that changes nothing cannot change a pixel: the encoder's state at every draw is
// the same as without the cache. That holds only while every set of a remembered slot goes through
// here, or the code that sets it directly calls forget...() after it. The audit of who else sets
// state on the encoders that run through the cache (G-buffer, sun shadow map, refraction, picking,
// smog objects) is in Device.mm; ZD_NO_STATE_CACHE=1 turns the cache off (every set goes
// through), for comparing a frame with and without it.
//
// A render encoder lives for one pass, on the one thread that encodes the frame, one at a time. The
// state belongs to the encoder most recently named to `of`: a different encoder starts empty (a new
// encoder has nothing set). The cache holds the encoder, so a new encoder can't take an old one's
// address.
//
// Also here: the vertex-buffer slots that the draws of the renderer agree on (a skinned draw's blend stream and
// bone palette, the frame's light list). Implemented in Device.mm; every pass of the Metal renderer uses it, through
// RendererImpl.h.

#include "Render/MetalForPlainCpp.h"

#include "Gear/Types.h"

namespace Host::Render {

// A skinned draw's vertex slots (include/OpGeom.hlsli kSkinBlendBuffer, kSkinPaletteBuffer)
constexpr NSUInteger kSkinBlendSlot = 5;
constexpr NSUInteger kSkinPaletteSlot = 6;
constexpr u32 kSkinVertexSlots = (1u << kSkinBlendSlot) | (1u << kSkinPaletteSlot);

// The frame's light list, which the SplashRabbids draws' vertex shaders read (constant GpuLight* [[buffer(3)]])
constexpr NSUInteger kLightsSlot = 3;

class EncoderState {
public:
    // The state of `encoder`: empty when `encoder` isn't the encoder the last call named
    static EncoderState& of(id<MTLRenderCommandEncoder> encoder);

    void pipeline(id<MTLRenderPipelineState> state);
    void depthStencil(id<MTLDepthStencilState> state);
    void cullMode(MTLCullMode mode);
    void stencilReference(u32 value);
    void fragmentTexture(id<MTLTexture> texture, NSUInteger index);
    void fragmentSampler(id<MTLSamplerState> sampler, NSUInteger index);
    void vertexBuffer(id<MTLBuffer> buffer, NSUInteger offset, NSUInteger index);

    // The sets of code outside the cache are on the encoder, so these slots are unknown again
    void forgetFragmentBindings();  // the textures and samplers
    void forgetFragmentSampler(NSUInteger index);
    void forgetVertexBuffers(u32 slotMask);  // bit n: vertex buffer slot n
    void forgetPipeline();                   // the pipeline and the depth-stencil state

    // The slots the cache remembers (Metal's limits for the sets the renderer makes)
    static constexpr NSUInteger kFragmentTextures = 16;
    static constexpr NSUInteger kFragmentSamplers = 4;
    static constexpr NSUInteger kVertexBuffers = 8;

private:
    EncoderState() = default;

    id<MTLRenderCommandEncoder> encoder_ = nil;
    id<MTLRenderPipelineState> pipeline_ = nil;
    id<MTLDepthStencilState> depthStencil_ = nil;
    MTLCullMode cullMode_ = MTLCullModeNone;
    u32 stencilReference_ = 0;

    // Which slots hold a known value (a slot set to nil is known)
    bool pipelineKnown_ = false;
    bool depthStencilKnown_ = false;
    bool cullKnown_ = false;
    bool stencilKnown_ = false;
    u32 textureKnown_ = 0;  // bit n: fragment texture slot n
    u32 samplerKnown_ = 0;  // bit n: fragment sampler slot n
    u32 bufferKnown_ = 0;   // bit n: vertex buffer slot n
    id<MTLTexture> textures_[kFragmentTextures] = {};
    id<MTLSamplerState> samplers_[kFragmentSamplers] = {};
    id<MTLBuffer> buffers_[kVertexBuffers] = {};
    NSUInteger offsets_[kVertexBuffers] = {};
};

}  // namespace Host::Render
