// The frame's GPU buffers, recycled, and the G-buffer's scene item draw.
//
// FrameBuffers is the pool of shared-storage buffers a frame makes for itself (a skinned part's bone palette, the
// particle, trail and effect vertices): a buffer goes back to a free list when the command buffers that draw it have
// completed, and a later frame takes it again instead of making a new one (FrameBuffers.h).
// Renderer::Impl::drawItem and its helpers are the draw of one scene item into the G-buffer (the BasicRabbids and
// CrackDirt decals); the other passes that draw scene items call them too.
//
// Was: frame_buffers.mm (FrameBuffers), gbuffer.mm (the Impl draw functions).
// Specified by: FrameBuffers.h, docs/performance_report.md (F3), docs/deviations.md #2.

#include "Render/Metal/FrameBuffers.h"

#include <algorithm>
#include <cstring>

#include "Render/Metal/Device.h"
#include "Render/Metal/RendererImpl.h"

namespace Host::Render {

namespace {

// The frame's recycled GPU buffers (FrameBuffers.h)
constexpr size_t kMinCapacity = 256;  // the smallest buffer (and Metal's constant-buffer offset alignment)

// what the free list holds at most; a returned buffer past it is let go
constexpr size_t kMaxPooledBytes = 96u << 20;

// The G-buffer's scene item draw
// DrawItem::cull (DrawItem.h, 0x5A8540)
constexpr u8 kCullNone = 0;
constexpr u8 kCullBackFaces = 1;

// The slots of a draw (shaders/rabbids/basic.hlsl): the uniforms are at buffer 2 of both stages, the textures and
// the diffuse's sampler are fragment slots
constexpr NSUInteger kDrawUniformsSlot = 2;
constexpr NSUInteger kDiffuseTextureSlot = 0;
constexpr NSUInteger kDiffuseSamplerSlot = 0;
constexpr NSUInteger kLightmapTextureSlot = 1;  // or the self-illumination mask
constexpr NSUInteger kUv1ParamsTextureSlot = 2;
constexpr NSUInteger kRgbaoTextureSlot = 3;
constexpr NSUInteger kNormalMapTextureSlot = 4;
constexpr NSUInteger kLightmapRnm2TextureSlot = 5;  // RNM2, RNM3 (stages 10 and 11)
constexpr NSUInteger kLightmapRnm3TextureSlot = 6;

// A lightmap whose scale's w is above this is an RNM one (its mode travels in lmOffset.w, see drawItem)
constexpr f32 kRnmLightmapMarker = 1.5f;

// The forward blend modes whose fog goes to black (GpuMaterial::blendMode, Materials.h)
constexpr u32 kBlendModeFogToBlackFirst = 3;
constexpr u32 kBlendModeFogToBlackSecond = 4;

// f4_FadeNearFar_Env's guard (0x4EFF50): the near distance stays this much under the far one
constexpr f32 kDecalFadeMinGap = 0.001f;

size_t capacityFor(size_t length) {
    size_t capacity = kMinCapacity;
    while (capacity < length) capacity <<= 1;
    return capacity;
}

}  // namespace

// The free list, shared with the completion handlers (they run on a thread of Metal's)
struct FrameBuffers::Shared {
    std::mutex mutex;
    std::map<size_t, std::vector<id<MTLBuffer>>> free;  // by capacity
    size_t pooledBytes = 0;
};

struct FrameBuffers::Frame {
    explicit Frame(u64 number, std::shared_ptr<Shared> shared) : number(number), shared(std::move(shared)) {}

    // Hands the frame's buffers back when it's over (no more are taken), has command buffers attached and all of
    // them have completed. Called with the free list's mutex held.
    void returnIfDone() {
        if (!closed || pending > 0 || attached.empty()) return;

        for (id<MTLBuffer> buffer : used) {
            const size_t capacity = size_t(buffer.length);
            if (shared->pooledBytes + capacity > kMaxPooledBytes) continue;

            shared->free[capacity].push_back(buffer);
            shared->pooledBytes += capacity;
        }

        used.clear();
        attached.clear();  // (the command buffers hold this frame through their handlers: the cycle ends here)
    }

    u64 number;  // the renderer's frame
    std::shared_ptr<Shared> shared;
    std::vector<id<MTLBuffer>> used;  // the buffers taken: the main thread's while the frame is open
    std::vector<id<MTLCommandBuffer>> attached;
    int pending = 0;  // the attached command buffers not yet completed
    bool closed = false;  // a later frame has begun: no more buffers are taken
};

FrameBuffers::FrameBuffers() : shared_(std::make_shared<Shared>()) {}

FrameBuffers::~FrameBuffers() = default;

// The frame `frame` is the one buffers are taken for: the one before it is over
void FrameBuffers::begin(u64 frame) {
    if (frame_ && frame_->number == frame) return;

    if (frame_) {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        frame_->closed = true;
        frame_->returnIfDone();
    }

    frame_ = std::make_shared<Frame>(frame, shared_);
}

id<MTLBuffer> FrameBuffers::take(id<MTLDevice> device, u64 frame, const void* bytes, size_t length) {
    begin(frame);

    const size_t capacity = capacityFor(length);
    id<MTLBuffer> buffer = nil;
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        auto pooled = shared_->free.find(capacity);
        if (pooled != shared_->free.end() && !pooled->second.empty()) {
            buffer = pooled->second.back();
            pooled->second.pop_back();
            shared_->pooledBytes -= capacity;
        }
    }

    if (buffer) {
        reused_++;
    } else {
        buffer = [device newBufferWithLength:capacity options:MTLResourceStorageModeShared];
        made_++;
        if (!buffer) return nil;
    }

    if (bytes) {
        std::memcpy(buffer.contents, bytes, length);
    } else {
        std::memset(buffer.contents, 0, length);
    }

    frame_->used.push_back(buffer);
    return buffer;
}

void FrameBuffers::attach(u64 frame, id<MTLCommandBuffer> commandBuffer) {
    begin(frame);

    std::shared_ptr<Frame> attachedFrame = frame_;
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        const bool alreadyAttached = std::find(attachedFrame->attached.begin(), attachedFrame->attached.end(),
                                               commandBuffer) != attachedFrame->attached.end();

        if (alreadyAttached) return;

        attachedFrame->attached.push_back(commandBuffer);
        attachedFrame->pending++;
    }

    [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer>) {
      std::lock_guard<std::mutex> lock(attachedFrame->shared->mutex);
      attachedFrame->pending--;
      attachedFrame->returnIfDone();
    }];
}

// The G-buffer draws (BasicRabbids and CrackDirt decals), also used by the other passes that draw
// scene items.
// D3D culls clockwise triangles (the back faces); Metal's front face is clockwise by default,
// so culling "front" keeps the outward faces
void Renderer::Impl::setCull(id<MTLRenderCommandEncoder> encoder, const DrawItem& item) {
    // (a nested ternary: an if chain over a local mode compiles to other instructions)
    EncoderState::of(encoder).cullMode(item.cull == kCullNone        ? MTLCullModeNone
                                       : item.cull == kCullBackFaces ? MTLCullModeFront
                                                                     : MTLCullModeBack);
}

// For callers outside the encoder cache (renderer.mm's G-buffer pass, sun.mm, effects.mm, the pick and
// projector draws), which set textures and the skinning's vertex slots on the encoder themselves before
// this call: those slots are forgotten first (Device.mm lists who sets what).
void Renderer::Impl::drawIndexed(id<MTLRenderCommandEncoder> encoder, const DrawItem& item, FrameStats& stats) {
    EncoderState& state = EncoderState::of(encoder);
    state.forgetFragmentBindings();
    state.forgetVertexBuffers(kSkinVertexSlots);

    drawIndexedCached(encoder, item, stats);
}

// The same, for callers that set everything through EncoderState (forward.mm, shadows.mm)
void Renderer::Impl::drawIndexedCached(id<MTLRenderCommandEncoder> encoder, const DrawItem& item, FrameStats& stats) {
    setCull(encoder, item);
    EncoderState::of(encoder).vertexBuffer(item.mesh->vertices, 0, 0);

    [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                        indexCount:item.part->indexCount
                         indexType:MTLIndexTypeUInt32
                       indexBuffer:item.mesh->indices
                 indexBufferOffset:item.part->firstIndex * sizeof(u32)];
    stats.drawCalls++;
}

// Draws the items, skipping those whose bounding sphere is outside the frustum (if any).
void Renderer::Impl::drawItems(id<MTLRenderCommandEncoder> encoder, const std::vector<DrawItem>& items,
                               FrameStats& stats, bool bindTextures, const Frustum* frustum) {
    for (const DrawItem& item : items) {
        if (frustum && !visible(*frustum, item)) continue;

        drawItem(encoder, item, stats, bindTextures);
    }
}

// One item: its uniforms (the material's parameters over the item's own), its textures, its one indexed draw.
// Kept whole: the calls on the encoder are the draw, and the uniforms are built in the order the shaders expect.
void Renderer::Impl::drawItem(id<MTLRenderCommandEncoder> encoder, const DrawItem& item, FrameStats& stats,
                              bool bindTextures) {
    setCull(encoder, item);
    {
        EncoderState& state = EncoderState::of(encoder);
        state.vertexBuffer(item.mesh->vertices, 0, 0);

        DrawUniforms uniforms = item.uniforms;
        scalePrecomp(uniforms, precompFactor(item));  // 0x5AF630
        worldViewProj(uniforms.model, uniforms.modelViewProj);
        uniforms.uvScale[0] = uniforms.uvScale[1] = 1;

        if (bindTextures) {
            const GpuMaterial& material = *item.material;
            uniforms.params[1] = material.alphaThreshold;
            uniforms.params[2] = material.uv1Params ? 1.0f : 0.0f;
            std::copy(material.diffuseMultiplier, material.diffuseMultiplier + 4, uniforms.diffuseMultiplier);

            // An instance's BasicRabbids or VertexLitTransparency layer draws with the colour alpha the gamecode set (0x10006:
            // 0x4FFDC0 multiplies BasicRabbids' +0x78 into the diffuse multiplier's alpha, VertexLitTransparency's +0x1C0 is its alpha)
            if (item.matAnim && material.basicRabbids)
                uniforms.diffuseMultiplier[3] = item.matAnim->colorAlpha * material.diffuseIntensity;
            else if (item.matAnim && material.vertexTransparency)
                uniforms.diffuseMultiplier[3] = item.matAnim->colorAlpha;
            std::copy(material.rimParams, material.rimParams + 4, uniforms.rimParams);
            std::copy(material.features, material.features + 4, uniforms.features);

            if (material.selfIllum) {
                uniforms.params[1] = material.selfIllumThreshold;
                uniforms.features[2] = material.selfIllumMask;
                uniforms.features[3] = material.selfIllumOpacityMask;
                std::copy(material.selfIllumMaskColor, material.selfIllumMaskColor + 4, uniforms.decalDiffuse);
            }

            if (material.vertexTransparency) {
                std::copy(material.vertexSelfIllum, material.vertexSelfIllum + 3, uniforms.decalDiffuse);
            }

            if (material.basicOpaque) {
                LyN::K3D::uvMatrix(material.basicUv, globalTime, &uniforms.materialUv[0][0]);
                if (material.basicUv.planarWorld()) {
                    LyN::K3D::planarWorldGizmo(uniforms.model, &uniforms.materialUv[0][0]);
                }

                uniforms.features[0] = material.basicUv.planarProjected() ? 1 : 0;
                uniforms.features[1] = material.basicXyzMapping ? 1 : 0;
            }

            // An RNM lightmap's weights come from the material's normal map whether the lighting normal uses it or not
            // (precompLighting.fxh USE_RNM; shaders/rabbids/basic.hlsl basicPrecomp): its mode travels in lmOffset.w
            if (uniforms.lmScale[3] > kRnmLightmapMarker) uniforms.lmOffset[3] = float(material.features[3]);

            // deviations.md #2: the PC G-buffer ignores normal maps; its forward pass doesn't
            if (!options.normalMaps && material.alpha != LyN::K3D::AlphaMode::Blend) uniforms.features[3] = 0;

            uniforms.forward[0] = material.forwardFlags;
            uniforms.forward[1] = material.alpha == LyN::K3D::AlphaMode::Blend &&
                                  (material.blendMode == kBlendModeFogToBlackFirst ||
                                   material.blendMode == kBlendModeFogToBlackSecond);  // fog to black
            uniforms.features2[0] |= material.features2[0];
            for (int i = 1; i < 4; i++) uniforms.features2[i] = material.features2[i];

            if (material.decal) {
                uniforms.uvScale[0] = material.uvScale[0];
                uniforms.uvScale[1] = material.uvScale[1];
                std::copy(material.decalDiffuse, material.decalDiffuse + 4, uniforms.decalDiffuse);
                std::copy(material.decalSpecular, material.decalSpecular + 4, uniforms.decalSpecular);
                std::copy(material.decalAlpha, material.decalAlpha + 4, uniforms.decalAlpha);

                // f4_FadeNearFar_Env (0x4EFF50)
                f32 farDistance = material.fadeFar, nearDistance = material.fadeNear;
                if (farDistance - kDecalFadeMinGap - nearDistance < 0) nearDistance = farDistance - kDecalFadeMinGap;

                uniforms.decalFade[0] = -1.0f / (farDistance * farDistance - nearDistance * nearDistance);
                uniforms.decalFade[1] = -(uniforms.decalFade[0] * farDistance * farDistance);
            }

            [encoder setFragmentBytes:&uniforms length:sizeof(DrawUniforms) atIndex:kDrawUniformsSlot];

            // Each texture is bound when the encoder doesn't already have it in that slot (a part of the same
            // material, or the same white, binds nothing)
            state.fragmentTexture(item.material->diffuse, kDiffuseTextureSlot);

            // The diffuse's own address modes (0x54D430), set for every draw: the next may not have any. Only the
            // default sampler is remembered: sun.mm sets it itself on its encoder, and a draw's own would then
            // be taken for the one that's bound
            if (item.material->diffuseSampler) {
                [encoder setFragmentSamplerState:item.material->diffuseSampler atIndex:kDiffuseSamplerSlot];
                state.forgetFragmentSampler(kDiffuseSamplerSlot);
            } else {
                state.fragmentSampler(sampler, kDiffuseSamplerSlot);
            }

            state.fragmentTexture(material.selfIllum
                                      ? (material.selfIllumMaskTexture ? material.selfIllumMaskTexture : white)
                                      : item.lightmap,
                                  kLightmapTextureSlot);
            state.fragmentTexture(item.material->uv1Params ? item.material->uv1Params : white, kUv1ParamsTextureSlot);
            state.fragmentTexture(item.material->rgbao ? item.material->rgbao : white, kRgbaoTextureSlot);
            state.fragmentTexture(item.material->normalMap ? item.material->normalMap : white, kNormalMapTextureSlot);
            state.fragmentTexture(item.lightmapRnm[0] ? item.lightmapRnm[0] : white, kLightmapRnm2TextureSlot);
            state.fragmentTexture(item.lightmapRnm[1] ? item.lightmapRnm[1] : white, kLightmapRnm3TextureSlot);
        }

        [encoder setVertexBytes:&uniforms length:sizeof(DrawUniforms) atIndex:kDrawUniformsSlot];
        [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:item.part->indexCount
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:item.mesh->indices
                     indexBufferOffset:item.part->firstIndex * sizeof(u32)];
        stats.drawCalls++;
    }
}

}  // namespace Host::Render
