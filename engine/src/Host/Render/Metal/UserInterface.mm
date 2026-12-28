// The renderer's user-interface draws on Metal: what is drawn over the finished 3D frame (FIRe's movies, the STR
// strings) and the Bink videos that become a texture or fill the window.
//   - FirePass: FIRe's render device (vtable 0xC6BC58, 0x4BF600-0x4C3300). It implements LyN::FIRe::RenderDevice, so
//     the player's draw calls come in as triangles, stencil masks and displays; the pass makes the pipelines, samplers
//     and stencil states, and flush() encodes the recorded commands of a display. Renderer::Impl::encodeFire runs the
//     players.
//   - STR: Renderer::Impl::encodeStr draws the 2D text entries of a viewport, one glyph quad at a time.
//   - Video: Renderer::Impl::uploadVideoPlanes, encodeVideo (a Bink frame into its material texture),
//     encodeFullScreenVideo (a movie fitted to the window) and encodeBootImage (the 16:9 launch screen).
// Was: fire.mm, str.mm, video.mm.
// Specified by docs/formats/fire.md 2.4 and 8.2 (FIRe's device and its shaders), docs/formats/lighting.md (The GPU
// vertex data, for the glyph colour) and docs/formats/video.md (the Bink planes).
// Folded together in wave 4 from the files above.

#include "Render/Metal/UserInterface.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "FIRe/Draw.h"
#include "FIRe/EdgeShift.h"
#include "FIRe/FIRePlayer.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"
#include "K3D/WorldVisuals.h"
#include "Render/Metal/RendererImpl.h"
#include "Strings/Layout.h"
#include "Strings/StringSystem.h"

namespace Host::Render {

namespace {

// FIRe's vertex sizes in bytes (0x4BF970): two f32 for a position, two more for a UV, a D3DCOLOR (4 bytes) for a
// colour.
constexpr u32 kVertexSizeXY = 8;
constexpr u32 kVertexSizeXYColor = 12;
constexpr u32 kVertexSizeXYUV = 16;
constexpr u32 kVertexSizeXYUVColor = 20;

// Where each vertex input starts in a vertex: the UV follows the position, the colour follows the UV when there is one
// (the vertex declarations, +0x24C and +0x19C).
constexpr u32 kUvOffset = 8;
constexpr u32 kColorOffsetAfterPosition = 8;
constexpr u32 kColorOffsetAfterUv = 16;

// The vertex attribute slots of FIRe's shaders.
constexpr NSUInteger kAttributePosition = 0;
constexpr NSUInteger kAttributeUv = 1;
constexpr NSUInteger kAttributeColor = 2;

// The function constants of FIRe's shaders (shaders/material/G0/basic_Rendering.hlsl), by their index.
constexpr NSUInteger kFunctionConstantUseTex = 0;  // FIRE_USE_TEX
constexpr NSUInteger kFunctionConstantUseColor = 1;  // FIRE_USE_COLOR
constexpr NSUInteger kFunctionConstantUvInput = 2;  // the vertices carry UVs
constexpr NSUInteger kFunctionConstantColorInput = 3;  // the vertices carry a colour
constexpr NSUInteger kFunctionConstantMultiply = 4;  // FIRE_USE_MULT_ALPHABLEND
constexpr NSUInteger kFunctionConstantTexInBc4 = 5;  // TEX_IN_BC4

// The buffer slots of a FIRe draw: the vertices in the vertex stage's slot 0, the FireConst bytes in slot 1 of both
// stages.
constexpr NSUInteger kVertexBufferIndex = 0;
constexpr NSUInteger kFireConstIndex = 1;

// The depth-stencil states FirePass makes, one per Stencil mode (UserInterface.h).
constexpr int kStencilModeCount = 4;

// The stencil reference (+0x304): 0x7F after BeginDisplay and with no mask; a mask chain counts up from 0x80 and starts
// again there when it passes 0xFF (BeginSubmitMask, 0x4C1440).
constexpr u32 kStencilReferenceIdle = 0x7F;
constexpr u32 kStencilReferenceFirst = 0x80;
constexpr u32 kStencilReferenceLast = 0xFF;

// A pipeline's key: the vertex format in bits 0-1, then BC4 (bit 2), mask (bit 3) and the blend mode from bit 4; a
// mask's draws have no blend of their own, so they all carry the blend field 0xFF.
constexpr u32 kPipelineKeyBc4Shift = 2;
constexpr u32 kPipelineKeyMaskShift = 3;
constexpr u32 kPipelineKeyBlendShift = 4;
constexpr u32 kPipelineKeyMaskBlend = 0xFF;

// The player's flag 4: every bitmap smoothed (0x4BF700).
constexpr u32 kPlayerFlagSmoothAll = 4;

// The blend factor D3DRS_BLENDFACTOR 0xFFFF7F00 (set in flush): red 1, green 0x7F / 0xFF, blue 0, alpha 1.
constexpr f32 kBlendFactorGreen = 127.0f / 255;

// A texel is four bytes (the default white texture, a gradient ramp).
constexpr size_t kBytesPerPixel = 4;
constexpr u8 kWhiteByte = 255;

// FireConst's arrays: a column-major 4x4 matrix (16 floats) and a colour (4 channels).
constexpr int kMatrixFloats = 16;
constexpr int kColorChannels = 4;

// STR strings: a glyph is a quad of two triangles (six vertices) drawn with its uniforms in vertex slot 0; its packed
// colour is bytes red, green, blue, alpha (UBYTE4N, 0x5BA940), the low byte red.
constexpr u32 kGlyphVertexCount = 6;
constexpr NSUInteger kGlyphUniformIndex = 0;
constexpr u32 kColorByteMask = 0xFF;
constexpr u32 kColorGreenShift = 8;
constexpr u32 kColorBlueShift = 16;
constexpr u32 kColorAlphaShift = 24;
constexpr f32 kColorByteMax = 255.0f;

// The Bink planes: Y (luma), V and U (chroma at half the size), A (alpha, optional), in the order the shader samples
// them (0x4B7B30's YCrCb conversion). The video and boot-image passes draw one triangle that covers the target, with
// the "has alpha" flag in fragment slot 0.
constexpr int kBinkPlaneCount = 4;
constexpr int kBinkPlaneY = 0;
constexpr int kBinkPlaneV = 1;
constexpr int kBinkPlaneU = 2;
constexpr int kBinkPlaneAlpha = 3;
constexpr u32 kFullScreenTriangleVertexCount = 3;
constexpr NSUInteger kBinkAlphaFlagIndex = 0;

u32 vertexSize(LyN::FIRe::VertexFormat format) {  // 0x4BF970
    switch (format) {
        case LyN::FIRe::VertexFormat::XY:
            return kVertexSizeXY;
        case LyN::FIRe::VertexFormat::XYUV:
            return kVertexSizeXYUV;
        case LyN::FIRe::VertexFormat::XYColor:
            return kVertexSizeXYColor;
        case LyN::FIRe::VertexFormat::XYUVColor:
            return kVertexSizeXYUVColor;
    }

    return kVertexSizeXY;
}

// FireConst in basic_Rendering.hlsl
struct FireConst {
    f32 wvp[kMatrixFloats];
    f32 uv[kMatrixFloats];
    f32 colorTransformMul[kColorChannels];
    f32 colorTransformAdd[kColorChannels];
};

// A 2D affine (x' = a x + c y + tx, y' = b x + d y + ty) as a column-major 4x4
void affine4x4(f32 a, f32 b, f32 c, f32 d, f32 tx, f32 ty, f32 out[kMatrixFloats]) {
    const f32 matrix[kMatrixFloats] = {a, b, 0, 0, c, d, 0, 0, 0, 0, 1, 0, tx, ty, 0, 1};
    std::memcpy(out, matrix, sizeof(matrix));
}

// A view-rectangle edge in pixels (0x48CDA0: size x r + 0.5 rounded to the nearest, ties to even, as the x87 store
// does: 0 for 0, kept in the target)
u32 edgeInPixels(f32 fraction, u32 size) {
    return u32(std::clamp(std::lrint(f64(size) * fraction + 0.5), 0l, long(size)));
}

// One STR glyph's uniforms: its rectangle and UV rectangle in the target, its colour, the target's size.
struct StrGlyphUniform {
    f32 rect[4];
    f32 uv[4];
    f32 color[4];
    f32 viewport[2];
};

}  // namespace

// FIRe's render device on Metal: the player's draws over the frame, through
// shaders/material/G0/basic_Rendering.hlsl's Fire techniques (docs/formats/fire.md 2.4, 8.2).
FirePass::FirePass(id<MTLDevice> device, id<MTLLibrary> library, std::function<id<MTLTexture>(u32)> textures,
                   FrameBuffers& buffers)
    : device_(device), buffers_(buffers), library_(library), textures_(std::move(textures)) {
    // the depth-stencil descriptors (0x4C1440, 0x4C0240, 0x4BFE90, 0x4BFF40): depth ALWAYS without
    // writes in screen space, the stencil as the mask chain needs it
    for (int i = 0; i < kStencilModeCount; i++) {
        MTLDepthStencilDescriptor* descriptor = [MTLDepthStencilDescriptor new];
        if (i != kNone) {
            MTLStencilDescriptor* stencil = [MTLStencilDescriptor new];
            stencil.stencilCompareFunction = i == kReplace ? MTLCompareFunctionAlways : MTLCompareFunctionEqual;

            // (a nested ternary on purpose: an if chain compiles to other instructions)
            stencil.depthStencilPassOperation = i == kReplace     ? MTLStencilOperationReplace
                                                : i == kIncrement ? MTLStencilOperationIncrementClamp
                                                                  : MTLStencilOperationKeep;
            descriptor.frontFaceStencil = stencil;
            descriptor.backFaceStencil = stencil;
        }

        stencilStates_[i] = [device_ newDepthStencilStateWithDescriptor:descriptor];
    }

    // the default texture a draw without a bitmap samples (0x4BF700: DAT_00d93cb0 + 0x5C) [I: white]
    MTLTextureDescriptor* whiteDescriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                           width:1
                                                          height:1
                                                       mipmapped:NO];

    white_ = [device_ newTextureWithDescriptor:whiteDescriptor];
    const u8 whiteTexel[4] = {kWhiteByte, kWhiteByte, kWhiteByte, kWhiteByte};
    [white_ replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:whiteTexel bytesPerRow:kBytesPerPixel];
}

FirePass::~FirePass() = default;

// A gradient's ramp as a texture (0xB48650's A8R8G8B8, one mip level: 0x482130), made once
id<MTLTexture> FirePass::rampTexture(const LyN::FIRe::GradientRamp& ramp) {
    __strong id<MTLTexture>& texture = ramps_[ramp.id];
    if (!texture && ramp.width && ramp.height) {
        MTLTextureDescriptor* descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                               width:ramp.width
                                                              height:ramp.height
                                                           mipmapped:NO];

        texture = [device_ newTextureWithDescriptor:descriptor];
        [texture replaceRegion:MTLRegionMake2D(0, 0, ramp.width, ramp.height)
                   mipmapLevel:0
                     withBytes:ramp.pixels.data()
                   bytesPerRow:size_t(ramp.width) * kBytesPerPixel];
    }

    return texture;
}

// The sampler table (+0x370, 0x4C1EA0): POINT without mipmaps, or LINEAR with them; clamp or wrap
// as SetWrap set it
id<MTLSamplerState> FirePass::sampler(bool smooth, bool repeat) {
    __strong id<MTLSamplerState>& sampler = samplers_[smooth][repeat];
    if (!sampler) {
        MTLSamplerDescriptor* descriptor = [MTLSamplerDescriptor new];
        descriptor.minFilter = descriptor.magFilter =
            smooth ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        descriptor.mipFilter = smooth ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNotMipmapped;
        descriptor.sAddressMode = descriptor.tAddressMode =
            repeat ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        sampler = [device_ newSamplerStateWithDescriptor:descriptor];
    }

    return sampler;
}

// The key of a pipeline: the vertex format, BC4, mask and blend (a mask's draws have no blend of their own)
u32 FirePass::pipelineKey(LyN::FIRe::VertexFormat format, const LyN::FIRe::DrawState& drawState, bool mask) {
    const bool bc4 = !mask && drawState.textureBc4;
    const u32 blend = mask ? kPipelineKeyMaskBlend : u32(drawState.blend);

    return u32(format) | u32(bc4) << kPipelineKeyBc4Shift | u32(mask) << kPipelineKeyMaskShift |
           blend << kPipelineKeyBlendShift;
}

bool FirePass::pipelineMade(LyN::FIRe::VertexFormat format, const LyN::FIRe::DrawState& drawState, bool mask) const {
    return pipelines_.count(pipelineKey(format, drawState, mask)) != 0;
}

// The shader table (obj+0xAC, 0x4C1910): a draw's technique and defines by its vertex format
// (tech_FireBasicTexUVGen for 0 and 2, tech_FireBasicTex for 1 and 3; the vertex inputs by
// format), FIRE_USE_TEX | FIRE_USE_COLOR always, FIRE_USE_MULT_ALPHABLEND for the multiply blend
// (its shader byte 8), TEX_IN_BC4 for a BC4 texture; a mask's draws take no defines and write no
// colour. And its blend state (+0x3C0, 0x4C1EA0; separate alpha never on).
id<MTLRenderPipelineState> FirePass::pipeline(LyN::FIRe::VertexFormat format, const LyN::FIRe::DrawState& drawState,
                                              bool mask) {
    const bool uvGen = format == LyN::FIRe::VertexFormat::XY || format == LyN::FIRe::VertexFormat::XYColor;
    const bool uvInput = !uvGen;
    const bool colorInput = format == LyN::FIRe::VertexFormat::XYColor || format == LyN::FIRe::VertexFormat::XYUVColor;
    const bool defines = !mask;
    const bool bc4 = defines && drawState.textureBc4;
    const bool multiply = defines && drawState.blend == LyN::FIRe::BlendMode::Multiply;
    const u32 key = pipelineKey(format, drawState, mask);
    auto found = pipelines_.find(key);

    if (found != pipelines_.end()) return found->second;
    const auto compileStart = std::chrono::steady_clock::now();

    MTLFunctionConstantValues* constants = [MTLFunctionConstantValues new];
    [constants setConstantValue:&defines type:MTLDataTypeBool atIndex:kFunctionConstantUseTex];
    [constants setConstantValue:&defines type:MTLDataTypeBool atIndex:kFunctionConstantUseColor];
    [constants setConstantValue:&uvInput type:MTLDataTypeBool atIndex:kFunctionConstantUvInput];
    [constants setConstantValue:&colorInput type:MTLDataTypeBool atIndex:kFunctionConstantColorInput];
    [constants setConstantValue:&multiply type:MTLDataTypeBool atIndex:kFunctionConstantMultiply];
    [constants setConstantValue:&bc4 type:MTLDataTypeBool atIndex:kFunctionConstantTexInBc4];
    NSError* error = nil;
    id<MTLFunction> vertexFunction = [library_ newFunctionWithName:uvGen ? @"VS_FireBasicTexUVGen" : @"VS_FireBasicTex"
                                                    constantValues:constants
                                                             error:&error];
    id<MTLFunction> fragmentFunction =
        vertexFunction ? [library_ newFunctionWithName:@"PS_FireBasicTex" constantValues:constants error:&error] : nil;

    if (!vertexFunction || !fragmentFunction) {
        LOG_ERROR("fire: shader: %s", error.localizedDescription.UTF8String);
        return pipelines_[key] = nil;
    }

    MTLVertexDescriptor* vertexDescriptor = [MTLVertexDescriptor new];  // the vertex declarations (+0x24C, +0x19C)
    vertexDescriptor.attributes[kAttributePosition].format = MTLVertexFormatFloat2;
    vertexDescriptor.attributes[kAttributePosition].offset = 0;
    vertexDescriptor.attributes[kAttributePosition].bufferIndex = 0;
    if (uvInput) {
        vertexDescriptor.attributes[kAttributeUv].format = MTLVertexFormatFloat2;
        vertexDescriptor.attributes[kAttributeUv].offset = kUvOffset;
        vertexDescriptor.attributes[kAttributeUv].bufferIndex = 0;
    }

    if (colorInput) {  // a D3DCOLOR
        vertexDescriptor.attributes[kAttributeColor].format = MTLVertexFormatUChar4Normalized_BGRA;
        vertexDescriptor.attributes[kAttributeColor].offset = uvInput ? kColorOffsetAfterUv : kColorOffsetAfterPosition;
        vertexDescriptor.attributes[kAttributeColor].bufferIndex = 0;
    }

    vertexDescriptor.layouts[0].stride = vertexSize(format);
    MTLRenderPipelineDescriptor* pipelineDescriptor = [MTLRenderPipelineDescriptor new];
    pipelineDescriptor.vertexFunction = vertexFunction;
    pipelineDescriptor.fragmentFunction = fragmentFunction;
    pipelineDescriptor.vertexDescriptor = vertexDescriptor;
    pipelineDescriptor.colorAttachments[0].pixelFormat = metalPixelFormat(Renderer::kColorFormat);
    pipelineDescriptor.stencilAttachmentPixelFormat = MTLPixelFormatStencil8;
    auto* colorAttachment = pipelineDescriptor.colorAttachments[0];
    auto setBlend = [&](MTLBlendOperation operation, MTLBlendFactor source, MTLBlendFactor destination) {
        colorAttachment.blendingEnabled = YES;
        colorAttachment.rgbBlendOperation = colorAttachment.alphaBlendOperation = operation;
        colorAttachment.sourceRGBBlendFactor = colorAttachment.sourceAlphaBlendFactor = source;
        colorAttachment.destinationRGBBlendFactor = colorAttachment.destinationAlphaBlendFactor = destination;
#ifdef ZD_VR
        // The headset's HUD is an image of its own, whose alpha is what the HUD covers (the window's frame does not read it)
        if (source == MTLBlendFactorSourceAlpha)
            colorAttachment.sourceAlphaBlendFactor =
                destination == MTLBlendFactorOne ? MTLBlendFactorZero : MTLBlendFactorOne;
#endif
    };

    using BlendMode = LyN::FIRe::BlendMode;
    if (mask) {
        colorAttachment.writeMask = MTLColorWriteMaskNone;  // global blend 0x14
    } else if (drawState.blend == BlendMode::Normal) {
        setBlend(MTLBlendOperationAdd, MTLBlendFactorSourceAlpha, MTLBlendFactorOneMinusSourceAlpha);
    } else if (drawState.blend == BlendMode::Darken) {
        setBlend(MTLBlendOperationMin, MTLBlendFactorOne, MTLBlendFactorOne);
    } else if (drawState.blend == BlendMode::Multiply) {
        setBlend(MTLBlendOperationAdd, MTLBlendFactorDestinationColor, MTLBlendFactorZero);
    } else if (drawState.blend == BlendMode::Lighten) {
        setBlend(MTLBlendOperationMax, MTLBlendFactorOne, MTLBlendFactorOne);
    } else if (drawState.blend == BlendMode::Add) {
        setBlend(MTLBlendOperationAdd, MTLBlendFactorSourceAlpha, MTLBlendFactorOne);
    } else if (drawState.blend == BlendMode::Subtract) {
        setBlend(MTLBlendOperationReverseSubtract, MTLBlendFactorSourceAlpha, MTLBlendFactorOne);
    } else {
        // the modes without a state of their own fall back on +0x3F8: BLENDFACTOR / ONE with the
        // factor 0xFFFF7F00 (set in flush), dst + src x (1, 0.5, 0, 1)
        setBlend(MTLBlendOperationAdd, MTLBlendFactorBlendColor, MTLBlendFactorOne);
    }

    id<MTLRenderPipelineState> pipelineState = [device_ newRenderPipelineStateWithDescriptor:pipelineDescriptor
                                                                                       error:&error];
    if (Gear::switchGet("ZD_CPU_PROFILE"))
        Gear::trace(Gear::Channel::Profile, "ZD_CPU_PROFILE FIRe pipeline key %08X (%s): %.1f ms\n", key,
                    preparing_ ? "prepared" : "made at a draw",
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - compileStart).count());
    if (!pipelineState) LOG_ERROR("fire: pipeline: %s", error.localizedDescription.UTF8String);

    return pipelines_[key] = pipelineState;
}

// The pipelines the movies draw with (docs/formats/fire.md, the shaders by draw and the blend modes): the player
// computes the UVs itself, so the vertices carry them (formats 1 and 3), and the movies use the normal blend and,
// for the HUD's two clips, multiply; a bitmap is either a .tex or, for the fonts' pages, a BC4 coverage texture; a
// mask's draws take no defines and no blend of their own. The key is pipeline()'s. A draw outside this table (a
// movie with another blend mode, the formats the player never asks for) still makes its pipeline when it draws.
bool FirePass::prepare() {
    struct Wanted {
        LyN::FIRe::VertexFormat format;
        bool bc4;
        LyN::FIRe::BlendMode blend;
        bool mask;
    };

    // Columns: vertex format, BC4 texture, blend mode, mask draw.
    static const Wanted kWanted[] = {
        {LyN::FIRe::VertexFormat::XYUV, false, LyN::FIRe::BlendMode::Normal, false},
        {LyN::FIRe::VertexFormat::XYUV, true, LyN::FIRe::BlendMode::Normal, false},
        {LyN::FIRe::VertexFormat::XYUVColor, false, LyN::FIRe::BlendMode::Normal, false},
        {LyN::FIRe::VertexFormat::XYUVColor, true, LyN::FIRe::BlendMode::Normal, false},
        {LyN::FIRe::VertexFormat::XYUV, false, LyN::FIRe::BlendMode::Multiply, false},
        {LyN::FIRe::VertexFormat::XYUV, true, LyN::FIRe::BlendMode::Multiply, false},
        {LyN::FIRe::VertexFormat::XYUVColor, false, LyN::FIRe::BlendMode::Multiply, false},
        {LyN::FIRe::VertexFormat::XYUVColor, true, LyN::FIRe::BlendMode::Multiply, false},
        {LyN::FIRe::VertexFormat::XYUV, false, LyN::FIRe::BlendMode::Normal, true},
        {LyN::FIRe::VertexFormat::XYUVColor, false, LyN::FIRe::BlendMode::Normal, true},
    };
    for (const Wanted& wanted : kWanted) {
        LyN::FIRe::DrawState drawState;
        drawState.textureBc4 = wanted.bc4;
        drawState.blend = wanted.blend;
        if (pipelineMade(wanted.format, drawState, wanted.mask)) continue;
        preparing_ = true;
        pipeline(wanted.format, drawState, wanted.mask);
        preparing_ = false;

        return false;
    }

    return true;
}

void FirePass::displayFor(u32 ratio, u32 targetWidth, u32 targetHeight, u32& width, u32& height) {
    // (ZD_FIRE_DISPLAY_RATIO=0, diagnostic: the display at the target's size, the engine's old layout)
    static const char* overrideRatio = Gear::switchGet("ZD_FIRE_DISPLAY_RATIO");
    LyN::FIRe::fireDisplaySize(overrideRatio ? u32(std::atoi(overrideRatio)) : ratio, targetWidth, targetHeight,
                               targetWidth, targetHeight, width, height);
}

void FirePass::encode(id<MTLCommandBuffer> commandBuffer, id<MTLTexture> target, u32 targetWidth, u32 targetHeight,
                      u32 ratio, const FireRecording& player, const f32 rect[4], const f32* clip, u64 frame,
                      const EdgeMargins* margins) {
    cb_ = commandBuffer;
    frame_ = frame;
    target_ = target;
    width_ = targetWidth;
    height_ = targetHeight;

    // The display: the render device's size for the game's ratio (0x4C1620), which the view's rectangle
    // (the whole target here, the viewport's size) is stretched over (flush)
    displayFor(ratio, targetWidth, targetHeight, displayWidth_, displayHeight_);
    if (Gear::traceOn(Gear::Channel::FireDisplay))
        Gear::traceWrite(Gear::Channel::FireDisplay, "fire display ratio %u: %ux%u over target %ux%u\n", ratio,
                         displayWidth_, displayHeight_, targetWidth, targetHeight);

    // The view's rectangle in pixels (0x48CDA0: each edge size x r + 0.5 rounded to the nearest, ties to
    // even, as the x87 store does: 0 for 0, kept in the target)
    const u32 left = edgeInPixels(rect[0], targetWidth);
    const u32 top = edgeInPixels(rect[1], targetHeight);
    const u32 right = edgeInPixels(rect[0] + rect[2], targetWidth);
    const u32 bottom = edgeInPixels(rect[1] + rect[3], targetHeight);

    rect_[0] = left;
    rect_[1] = top;
    rect_[2] = right > left ? right - left : 0;
    rect_[3] = bottom > top ? bottom - top : 0;
    scissor_ = {rect_[0], rect_[1], rect_[2], rect_[3]};
    if (clip) {
        const u32 clipLeft = std::max(left, edgeInPixels(clip[0], targetWidth));
        const u32 clipTop = std::max(top, edgeInPixels(clip[1], targetHeight));
        const u32 clipRight = std::min(right, edgeInPixels(clip[0] + clip[2], targetWidth));
        const u32 clipBottom = std::min(bottom, edgeInPixels(clip[1] + clip[3], targetHeight));

        scissor_ = {clipLeft, clipTop, clipRight > clipLeft ? clipRight - clipLeft : 0,
                    clipBottom > clipTop ? clipBottom - clipTop : 0};
    }

    smoothAll_ = (player.playerFlags() & kPlayerFlagSmoothAll) != 0;
    if (!stencil_ || stencil_.width != targetWidth || stencil_.height != targetHeight) {
        MTLTextureDescriptor* descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatStencil8
                                                               width:targetWidth
                                                              height:targetHeight
                                                           mipmapped:NO];

        descriptor.usage = MTLTextureUsageRenderTarget;
        descriptor.storageMode = MTLStorageModePrivate;
        stencil_ = [device_ newTextureWithDescriptor:descriptor];
    }

    // The widescreen setting (docs/after-finishing/widescreen.md 4.5): the display's rectangle is the safe area and the
    // target is larger; the tagged draws move out by their edge's margin, in display pixels
    extended_ = margins != nullptr;
    wideScissor_ = {0, 0, targetWidth, targetHeight};
    if (margins && rect_[2] > 0 && rect_[3] > 0) {
        LyN::FIRe::EdgeShift shift;
        shift.left = margins->left * f32(displayWidth_) / f32(rect_[2]);
        shift.right = margins->right * f32(displayWidth_) / f32(rect_[2]);
        shift.top = margins->top * f32(displayHeight_) / f32(rect_[3]);
        shift.bottom = margins->bottom * f32(displayHeight_) / f32(rect_[3]);
        shift.displayWidth = displayWidth_;
        shift.displayHeight = displayHeight_;

        LyN::FIRe::EdgeShiftDevice shifted(*this, shift);
        player.replay(shifted);
    } else {
        player.replay(*this);
    }

    extended_ = false;
    cb_ = nil;
    target_ = nil;
}

// The frame's FIRe pass is over: nothing else draws into it
void FirePass::finish() {
    if (encoder_) [encoder_ endEncoding];
    encoder_ = nil;
    encoderTarget_ = nil;
}

// The display's size, 0x4C1620's for the ratio: 800 x 450 for the game's, not the target's
void FirePass::displaySize(u32& width, u32& height) const {
    width = displayWidth_;
    height = displayHeight_;
}

// BeginDisplay (0x4BF7C0) in screen space: the stencil reference back to 0x7F, no mask. The
// background fill (0x4BFA10) needs the player's flag 2, which nothing sets (the DLL only clears
// it, 0x1019F929)
void FirePass::beginDisplay() {
    commands_.clear();
    vertices_.clear();
    stencilMode_ = kNone;
    reference_ = kStencilReferenceIdle;
    clearPending_ = false;
}

void FirePass::drawTriangles(const LyN::FIRe::DrawState& drawState, LyN::FIRe::VertexFormat format,
                             const void* vertices, u32 count) {
    if (!count) return;
    const size_t bytes = size_t(count) * vertexSize(format);
    const size_t offset = vertices_.size();
    vertices_.resize(offset + bytes);
    std::memcpy(vertices_.data() + offset, vertices, bytes);

    // a further mask's triangles test the reference NextNestedMask had before it raised it
    const u8 reference = u8(stencilMode_ == kIncrement ? reference_ - 1 : reference_);
    commands_.push_back(
        {drawState, format, offset, count, stencilMode_, reference, std::exchange(clearPending_, false)});
    commands_.back().wide = extended_ && drawState.anchor != LyN::FIRe::Anchor::None;
}

// BeginSubmitMask (0x4C1440): the reference up by one, the stencil cleared on a frame's first mask
// and when the reference passes 0xFF (back to 0x80); the mask's triangles REPLACE it, colour off
void FirePass::beginSubmitMask() {
    if (reference_ == kStencilReferenceIdle || reference_ >= kStencilReferenceLast) {
        clearPending_ = true;
        reference_ = kStencilReferenceFirst;
    } else {
        reference_++;
    }

    stencilMode_ = kReplace;
}

// NextNestedMask (0x4C0240): a further mask in the chain, EQUAL the reference, INCR, then the
// reference up by one
void FirePass::nextNestedMask() {
    stencilMode_ = kIncrement;
    reference_++;
}

// EndSubmitMask (0x4BFE90): what's masked draws where the stencil equals the reference
void FirePass::endSubmitMask() { stencilMode_ = kTest; }

// DisableMask (0x4BFF40): no stencil
void FirePass::disableMask() { stencilMode_ = kNone; }

void FirePass::endDisplay() { flush(); }

void FirePass::flush() {
    if (commands_.empty() || !cb_) return;
    buffers_.attach(frame_, cb_);
    id<MTLBuffer> vertexBuffer = buffers_.take(device_, frame_, vertices_.data(), vertices_.size());

    // A pass with its stencil cleared at the start
    auto beginRenderPass = [&](bool clear) {
        finish();
        MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        descriptor.colorAttachments[0].texture = target_;
        descriptor.colorAttachments[0].loadAction = MTLLoadActionLoad;
        descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        descriptor.stencilAttachment.texture = stencil_;
        descriptor.stencilAttachment.loadAction = clear ? MTLLoadActionClear : MTLLoadActionLoad;
        descriptor.stencilAttachment.clearStencil = 0;
        descriptor.stencilAttachment.storeAction = MTLStoreActionStore;
        encoder_ = [cb_ renderCommandEncoderWithDescriptor:descriptor];
        encoderTarget_ = target_;
        encoder_.label = @"fire";

        // the view's rectangle: K3D keeps the viewport the whole target and scissors to it (0x4772B0)
        [encoder_ setScissorRect:scissor_];
        EncoderState::of(encoder_).cullMode(MTLCullModeNone);  // CULLMODE NONE (0x4AB820)
        [encoder_ setBlendColorRed:1 green:kBlendFactorGreen blue:0 alpha:1];  // D3DRS_BLENDFACTOR 0xFFFF7F00
    };

    // The display's pass is the one still open from the frame's previous display when this display's first
    // draws (up to its first stencil clear) use no stencil: the clear at the start of a pass can't then be seen,
    // so the draws go on in the open pass. The colour is loaded from and stored to the same target either way,
    // so the pixels are the same.
    bool stencilUnseen = true;
    for (const Command& command : commands_) {
        if (command.clearStencil) break;
        stencilUnseen &= command.stencil == kNone;
    }

    bool cleanPass = false;  // the pass has no draw yet and its stencil is cleared
    if (encoder_ && encoderTarget_ == target_ && stencilUnseen) {
        [encoder_ setScissorRect:scissor_];  // this display's view rectangle
    } else {
        beginRenderPass(true);
        cleanPass = true;
    }

    // the display's pixels to clip space: an orthographic projection of the display (0xB63A40;
    // its half-pixel offset is D3D9's pixel centres, none on Metal) into the view's rectangle
    // (0x4C0800 from the display entry's rectangle: a display pixel p at the rectangle's left + p x
    // its width / the display's, 0x4C1620's size)
    const f32 scaleX = f32(rect_[2]) / f32(displayWidth_);
    const f32 scaleY = f32(rect_[3]) / f32(displayHeight_);
    const f32 clipScaleX = 2.0f * scaleX / width_;
    const f32 clipScaleY = -2.0f * scaleY / height_;
    const f32 clipBiasX = 2.0f * f32(rect_[0]) / width_ - 1.0f;
    const f32 clipBiasY = 1.0f - 2.0f * f32(rect_[1]) / height_;

    bool scissorWide = false;  // the encoder holds wideScissor_ (a pass starts with the display's)
    for (const Command& command : commands_) {
        if (command.clearStencil && !cleanPass) {
            beginRenderPass(true);
            cleanPass = true;
            scissorWide = false;
        }

        if (command.wide != scissorWide) {
            [encoder_ setScissorRect:command.wide ? wideScissor_ : scissor_];
            scissorWide = command.wide;
        }

        const LyN::FIRe::DrawState& drawState = command.state;
        const bool mask = command.stencil == kReplace || command.stencil == kIncrement;
        id<MTLRenderPipelineState> pipelineState = pipeline(command.format, drawState, mask);

        if (!pipelineState) continue;

        // (a nested ternary on purpose: an if chain compiles to other instructions, with the texture retained twice)
        id<MTLTexture> bitmapTexture = drawState.ramp      ? rampTexture(*drawState.ramp)
                                       : drawState.texture ? textures_(drawState.texture)
                                                           : white_;

        if (!bitmapTexture) continue;  // [I] a texture that didn't load: the draw is skipped
        FireConst fireConst{};
        const LyN::FIRe::Affine& matrix = drawState.matrix;
        affine4x4(clipScaleX * matrix.a, clipScaleY * matrix.b, clipScaleX * matrix.c, clipScaleY * matrix.d,
                  clipScaleX * matrix.tx + clipBiasX, clipScaleY * matrix.ty + clipBiasY, fireConst.wvp);
        const LyN::FIRe::Affine& uvMatrix = drawState.uvMatrix;
        affine4x4(uvMatrix.a, uvMatrix.b, uvMatrix.c, uvMatrix.d, uvMatrix.tx, uvMatrix.ty, fireConst.uv);
        for (int i = 0; i < kColorChannels; i++) {
            fireConst.colorTransformMul[i] = drawState.color[i] * drawState.mult[i];  // 0x4C0800: +0x50 x +0x60
            fireConst.colorTransformAdd[i] = drawState.add[i];
        }

        EncoderState& encoderState = EncoderState::of(encoder_);
        encoderState.pipeline(pipelineState);
        encoderState.depthStencil(stencilStates_[command.stencil]);
        encoderState.stencilReference(command.reference);
        encoderState.vertexBuffer(vertexBuffer, command.offset, kVertexBufferIndex);
        [encoder_ setVertexBytes:&fireConst length:sizeof(fireConst) atIndex:kFireConstIndex];
        [encoder_ setFragmentBytes:&fireConst length:sizeof(fireConst) atIndex:kFireConstIndex];
        encoderState.fragmentTexture(bitmapTexture, 0);
        encoderState.fragmentSampler(sampler(drawState.smooth || smoothAll_, drawState.repeat), 0);
        [encoder_ drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:command.count];
        cleanPass = false;
    }

    commands_.clear();
    vertices_.clear();
}

// The players over the finished frame, one display each in order: after the post chain and the
// debug overlays, into its output, as the exe draws its HUD players after 0x4B8BE0's post chain
// and the cinematic bars (0x47FD00 -> 0x4C1050 -> 0x62A6D0)
void Renderer::Impl::encodeFire(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 targetWidth,
                                u32 targetHeight, const std::vector<FireRecording>& players, const f32 rect[4],
                                const f32* clip, const EdgeMargins* margins) {
    FirePass& fire = fireDevice();
    for (const FireRecording& player : players)
        fire.encode(commandBuffer, output.colorAttachments[0].texture, targetWidth, targetHeight,
                    LyN::K3D::renderGlobals().ratio, player, rect, clip, shFrameStamp, margins);
    fire.finish();  // (the players' displays share a pass where they can: the next pass starts after it)
}

FirePass& Renderer::Impl::fireDevice() {
    if (!firePass)
        firePass = std::make_unique<FirePass>(
            device, shaderLibrary("material/G0/basic_Rendering"),
            [this](u32 key) -> id<MTLTexture> { return assets ? rawTexture(key, *assets) : nil; }, frameBuffers);

    return *firePass;
}

bool Renderer::Impl::prepareFirePipelines() {
    if (!firePrepared) firePrepared = fireDevice().prepare();
    return firePrepared;
}

void Renderer::Impl::encodeStr(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 targetWidth,
                               u32 targetHeight, u32 viewport, const f32 rect[4], const u32* layoutSize,
                               const f32* scissor, const Gear::Mat4* worldToClip) {
    // 0x4AA9A0 selects a viewport and sorts its entries by +0x16 order.
    // The main renderer is viewport zero; a later display entry draws its own (the controller's
    // pointer, 0x10198190, is viewport 3's) in its view's rectangle (Renderer::setDisplays).
    // An entry whose time ran out in this frame's count (0x4AAF70) is drawn once more (flag 8), by
    // each display that draws its viewport
    const auto& entries = stringEntries;  // the frame's (Renderer::takeSubmission)
    const auto& sources = LyN::Strings::system().sources();
    if (!assets || sources.empty()) return;
    std::vector<const LyN::Strings::Entry*> selected;
    for (const auto& candidate : entries)
        if ((candidate.displayed || candidate.expiring) && candidate.viewport == viewport && !candidate.threeD)
            selected.push_back(&candidate);
    // (a ZD_VR build: the entries' places are in the world, seen through this projection)
    std::vector<LyN::Strings::Entry> projected;
    if (worldToClip) {
        projected.reserve(selected.size());
        for (const auto* entry : selected) {
            const auto& m = worldToClip->m;
            const auto [x, y, z] = entry->position;
            const f32 w = m[3] * x + m[7] * y + m[11] * z + m[15];
            if (w <= 0) continue;
            projected.push_back(*entry);
            projected.back().position = {0.5f + 0.5f * (m[0] * x + m[4] * y + m[8] * z + m[12]) / w,
                                         0.5f - 0.5f * (m[1] * x + m[5] * y + m[9] * z + m[13]) / w, 0};
        }

        selected.clear();
        for (const auto& entry : projected) selected.push_back(&entry);
    }

    if (selected.empty()) return;
    std::stable_sort(selected.begin(), selected.end(),
                     [](const auto* first, const auto* second) { return first->order < second->order; });
    if (!strPipeline)
        strPipeline = makePipeline(fn("material/str_text", "VS_STR"), fn("material/str_text", "PS_STR"),
                                   {metalPixelFormat(kColorFormat)}, MTLPixelFormatInvalid, nil, true);

    // 0x4AA9A0(view,1,0) marks 2D descriptors with flag 1; 0x48E0D0
    // retains it on their batch. 0x48DF00 skips them until the final
    // 0x47F5E0 flush, after post-processing and FIRe, into the window target.
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output.colorAttachments[0].texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "STR text");

    // The view's rectangle in pixels (0x48CDA0's edges, as FIRe's): its scissor, and a display pixel
    // p at the rectangle's left + p x its width / the display's [I: the 2D batch's projection is
    // taken as FIRe's, 0x4C0800]
    const u32 left = edgeInPixels(rect[0], targetWidth);
    const u32 top = edgeInPixels(rect[1], targetHeight);
    const u32 right = std::max(edgeInPixels(rect[0] + rect[2], targetWidth), left);
    const u32 bottom = std::max(edgeInPixels(rect[1] + rect[3], targetHeight), top);
    const u32 layoutWidth = layoutSize ? layoutSize[0] : targetWidth;
    const u32 layoutHeight = layoutSize ? layoutSize[1] : targetHeight;
    const f32 scaleX = f32(right - left) / f32(layoutWidth);
    const f32 scaleY = f32(bottom - top) / f32(layoutHeight);

    if (scissor) {
        const u32 scissorLeft = edgeInPixels(scissor[0], targetWidth);
        const u32 scissorTop = edgeInPixels(scissor[1], targetHeight);
        const u32 scissorRight = std::max(edgeInPixels(scissor[0] + scissor[2], targetWidth), scissorLeft);
        const u32 scissorBottom = std::max(edgeInPixels(scissor[1] + scissor[3], targetHeight), scissorTop);

        [encoder setScissorRect:(MTLScissorRect){scissorLeft, scissorTop, scissorRight - scissorLeft,
                                                 scissorBottom - scissorTop}];
    } else {
        [encoder setScissorRect:(MTLScissorRect){left, top, right - left, bottom - top}];
    }

    [encoder setRenderPipelineState:strPipeline];
    [encoder setFragmentSamplerState:clampSampler atIndex:0];
    for (const LyN::Strings::Entry* entry : selected) {
        const LyN::Strings::TextLayout textLayout = LyN::Strings::layout(*entry, sources, layoutWidth, layoutHeight);
        for (const LyN::Strings::GlyphQuad& quad : textLayout.glyphs) {
            id<MTLTexture> glyphTexture = rawTexture(quad.textureKey, *assets);
            if (!glyphTexture || quad.width <= 0 || quad.height <= 0) continue;

            // The glyph's packed colour goes into the quad's vertices as it is (0x48E770: the vertex's
            // +0x14), whose colour 0 the engine's type table declares UBYTE4N (0x5BA940; docs/formats/
            // lighting.md, The GPU vertex data): bytes red, green, blue, alpha, so the low byte is red
            // (/C's 0x0000FF, the controller's pressed "/CFF0000FF/+", draws red as in retail)
            const f32 alpha = f32((quad.color >> kColorAlphaShift) & kColorByteMask) / kColorByteMax;
            StrGlyphUniform glyphUniform = {
                {f32(left) + quad.x * scaleX, f32(top) + quad.y * scaleY, quad.width * scaleX, quad.height * scaleY},
                {quad.u0, quad.v0, quad.u1, quad.v1},
                {f32(quad.color & kColorByteMask) / kColorByteMax * quad.colorMul[0],
                 f32((quad.color >> kColorGreenShift) & kColorByteMask) / kColorByteMax * quad.colorMul[1],
                 f32((quad.color >> kColorBlueShift) & kColorByteMask) / kColorByteMax * quad.colorMul[2],
                 std::min(alpha * quad.colorMul[3], 1.0f)},
                {f32(targetWidth), f32(targetHeight)}};
            [encoder setVertexBytes:&glyphUniform length:sizeof(glyphUniform) atIndex:kGlyphUniformIndex];
            [encoder setFragmentTexture:glyphTexture atIndex:0];
            [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:kGlyphVertexCount];
        }
    }

    [encoder endEncoding];
}

// The animated TEX subtype-1 path (0x54E8E0 -> 0x4DA240) supplies Bink planes to
// the YCrCb conversion selected by 0x4B7B30. The decoded frame remains a normal
// material texture; only its contents change at the Bink frame cadence (0x6AFA10).
void Renderer::Impl::uploadVideoPlanes(VideoTexture& video, const LyN::Bink::Frame* frame) {
    if (!frame) return;
    const std::vector<u8>* pixels[kBinkPlaneCount] = {&frame->y, &frame->v, &frame->u, &frame->a};
    for (int i = 0; i < kBinkPlaneCount; ++i) {
        if (pixels[i]->empty()) continue;
        const bool fullSize = i == kBinkPlaneY || i == kBinkPlaneAlpha;
        const u32 width = fullSize ? frame->width : (frame->width + 1) / 2;
        const u32 height = fullSize ? frame->height : (frame->height + 1) / 2;

        if (!video.planes[i] || video.planes[i].width != width || video.planes[i].height != height) {
            MTLTextureDescriptor* descriptor =
                [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                   width:width
                                                                  height:height
                                                               mipmapped:NO];

            descriptor.usage = MTLTextureUsageShaderRead;
            video.planes[i] = [device newTextureWithDescriptor:descriptor];
        }

        [video.planes[i] replaceRegion:MTLRegionMake2D(0, 0, width, height)
                           mipmapLevel:0
                             withBytes:pixels[i]->data()
                           bytesPerRow:width];
    }
}

void Renderer::Impl::encodeFullScreenVideo(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output,
                                           u32 targetWidth, u32 targetHeight) {
    // 0x796900 uses the same Bink planes as a subtype-1 TEX but selects the
    // full-window target. 0x4B64B0 centers the clip at its native aspect.
    const LyN::Bink::Frame* frame = nullptr;
    for (const auto& event : eventVideoFrames)
        if (event.fullScreen && event.frame && event.display == 0) frame = event.frame;
    if (!frame || !targetWidth || !targetHeight) return;
    uploadVideoPlanes(fullScreenVideo, frame);
    if (!binkPass) {
        binkPass = makePipeline(fn("core/bink", "VS_Bink"), fn("core/bink", "PS_Bink"), {MTLPixelFormatBGRA8Unorm},
                                MTLPixelFormatInvalid, nil);
    }

    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output.colorAttachments[0].texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:pass];
    encoder.label = @"Bink full-screen video";
    const double aspect = double(frame->width) / double(std::max(frame->height, 1u));
    const double width = std::min(double(targetWidth), double(targetHeight) * aspect);
    const double height = std::min(double(targetHeight), double(targetWidth) / aspect);

    [encoder setViewport:MTLViewport{(double(targetWidth) - width) * 0.5, (double(targetHeight) - height) * 0.5, width,
                                     height, 0.0, 1.0}];
    [encoder setRenderPipelineState:binkPass];
    for (NSUInteger i = 0; i < kBinkPlaneCount; ++i)
        [encoder setFragmentTexture:fullScreenVideo.planes[i] ?: fullScreenVideo.planes[kBinkPlaneY] atIndex:i];
    [encoder setFragmentSamplerState:clampSampler atIndex:0];
    const u32 hasAlpha = fullScreenVideo.planes[kBinkPlaneAlpha] != nil;
    [encoder setFragmentBytes:&hasAlpha length:sizeof(hasAlpha) atIndex:kBinkAlphaFlagIndex];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:kFullScreenTriangleVertexCount];
    [encoder endEncoding];
}

void Renderer::Impl::encodeBootImage(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output,
                                     u32 targetWidth, u32 targetHeight) {
    if (!bootImageKey || !assets || !targetWidth || !targetHeight) return;
    id<MTLTexture> source = texture(bootImageKey, *assets);
    if (!source) return;
    if (!bootImagePass)
        bootImagePass = makePipeline(fn("core/bink", "VS_Bink"), fn("core/bink", "PS_BootImage"),
                                     {MTLPixelFormatBGRA8Unorm}, MTLPixelFormatInvalid, nil);
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output.colorAttachments[0].texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:pass];
    encoder.label = @"BootSequence LaunchScreen.tex";

    // 0xBC1F10 fits the 16:9 image in the window and leaves black around it. [I, T114] The
    // flipped V and the fit at other aspect ratios aren't traced past 0x480D90/0x48DB00.
    constexpr double aspect = 16.0 / 9.0;
    const double width = std::min(double(targetWidth), double(targetHeight) * aspect);
    const double height = std::min(double(targetHeight), double(targetWidth) / aspect);

    [encoder setViewport:MTLViewport{(double(targetWidth) - width) * 0.5, (double(targetHeight) - height) * 0.5, width,
                                     height, 0.0, 1.0}];
    [encoder setRenderPipelineState:bootImagePass];
    [encoder setFragmentTexture:source atIndex:0];
    [encoder setFragmentSamplerState:clampSampler atIndex:0];
    [encoder setFragmentBytes:&bootImageAlpha length:sizeof(bootImageAlpha) atIndex:kBinkAlphaFlagIndex];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:kFullScreenTriangleVertexCount];
    [encoder endEncoding];
}

void Renderer::Impl::encodeVideo(id<MTLCommandBuffer> commandBuffer) {
    for (auto& [key, video] : videoTextures) {
        if (!video.dirty || !video.rgb || !video.planes[kBinkPlaneY] || !video.planes[kBinkPlaneV] ||
            !video.planes[kBinkPlaneU])
            continue;
        if (!binkTexturePass) {
            // 0x4B8060 renders into the material texture with flip=0; the
            // full-window caller 0x4B7F60 uses flip=1. Do not share its VS.
            binkTexturePass = makePipeline(fn("core/bink", "VS_BinkTexture"), fn("core/bink", "PS_Bink"),
                                           {MTLPixelFormatBGRA8Unorm}, MTLPixelFormatInvalid, nil);
        }

        MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
        pass.colorAttachments[0].texture = video.rgb;
        pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:pass];
        encoder.label = @"Bink animated texture";
        [encoder setRenderPipelineState:binkTexturePass];
        for (NSUInteger i = 0; i < kBinkPlaneCount; ++i)
            [encoder setFragmentTexture:video.planes[i] ?: video.planes[kBinkPlaneY] atIndex:i];
        [encoder setFragmentSamplerState:clampSampler atIndex:0];
        u32 hasAlpha = video.planes[kBinkPlaneAlpha] != nil;
        [encoder setFragmentBytes:&hasAlpha length:sizeof(hasAlpha) atIndex:kBinkAlphaFlagIndex];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:kFullScreenTriangleVertexCount];
        [encoder endEncoding];
        video.dirty = false;
    }
}

}  // namespace Host::Render
