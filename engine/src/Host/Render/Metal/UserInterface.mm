#include "Render/Metal/UserInterface.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "Render/Metal/RendererImpl.h"
#include "Gear/Logging/Log.h"
#include "FIRe/Draw.h"
#include "FIRe/FIRePlayer.h"
#include "K3D/WorldVisuals.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Strings/Layout.h"
#include "Strings/StringSystem.h"

// UserInterface (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   fire.mm                            (no class of its own)
//   str.mm                             (no class of its own)
//   video.mm                           (no class of its own)

namespace Host::Render {

// FIRe's render device on Metal: the player's draws over the frame, through
// shaders/material/G0/basic_Rendering.metal's Fire techniques (docs/formats/fire.md 2.4, 8.2).
namespace {

u32 vertexSize(LyN::FIRe::VertexFormat f) {  // 0x4BF970
    switch (f) {
        case LyN::FIRe::VertexFormat::XY:
            return 8;
        case LyN::FIRe::VertexFormat::XYUV:
            return 16;
        case LyN::FIRe::VertexFormat::XYColor:
            return 12;
        case LyN::FIRe::VertexFormat::XYUVColor:
            return 20;
    }

    return 8;
}

// FireConst in basic_Rendering.metal
struct FireConst {
    f32 wvp[16];
    f32 uv[16];
    f32 colorTransformMul[4];
    f32 colorTransformAdd[4];
};

// A 2D affine (x' = a x + c y + tx, y' = b x + d y + ty) as a column-major 4x4
void affine4x4(f32 a, f32 b, f32 c, f32 d, f32 tx, f32 ty, f32 out[16]) {
    const f32 m[16] = {a, b, 0, 0, c, d, 0, 0, 0, 0, 1, 0, tx, ty, 0, 1};
    std::memcpy(out, m, sizeof(m));
}

}  // namespace

FirePass::FirePass(id<MTLDevice> device, id<MTLLibrary> library, std::function<id<MTLTexture>(u32)> textures,
                   FrameBuffers& buffers)
    : device_(device), buffers_(buffers), library_(library), textures_(std::move(textures)) {
    // the depth-stencil descriptors (0x4C1440, 0x4C0240, 0x4BFE90, 0x4BFF40): depth ALWAYS without
    // writes in screen space, the stencil as the mask chain needs it
    for (int i = 0; i < 4; i++) {
        MTLDepthStencilDescriptor* d = [MTLDepthStencilDescriptor new];
        if (i != kNone) {
            MTLStencilDescriptor* s = [MTLStencilDescriptor new];
            s.stencilCompareFunction = i == kReplace ? MTLCompareFunctionAlways : MTLCompareFunctionEqual;
            s.depthStencilPassOperation = i == kReplace     ? MTLStencilOperationReplace
                                          : i == kIncrement ? MTLStencilOperationIncrementClamp
                                                            : MTLStencilOperationKeep;
            d.frontFaceStencil = s;
            d.backFaceStencil = s;
        }

        stencilStates_[i] = [device_ newDepthStencilStateWithDescriptor:d];
    }

    // the default texture a draw without a bitmap samples (0x4BF700: DAT_00d93cb0 + 0x5C) [I: white]
    MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                                  width:1
                                                                                 height:1
                                                                              mipmapped:NO];

    white_ = [device_ newTextureWithDescriptor:td];
    const u8 px[4] = {255, 255, 255, 255};
    [white_ replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:px bytesPerRow:4];
}

FirePass::~FirePass() = default;

// A gradient's ramp as a texture (0xB48650's A8R8G8B8, one mip level: 0x482130), made once
id<MTLTexture> FirePass::rampTexture(const LyN::FIRe::GradientRamp& ramp) {
    __strong id<MTLTexture>& t = ramps_[ramp.id];
    if (!t && ramp.width && ramp.height) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                     width:ramp.width
                                                                                    height:ramp.height
                                                                                 mipmapped:NO];

        t = [device_ newTextureWithDescriptor:d];
        [t replaceRegion:MTLRegionMake2D(0, 0, ramp.width, ramp.height)
             mipmapLevel:0
               withBytes:ramp.pixels.data()
             bytesPerRow:size_t(ramp.width) * 4];
    }

    return t;
}

// The sampler table (+0x370, 0x4C1EA0): POINT without mipmaps, or LINEAR with them; clamp or wrap
// as SetWrap set it
id<MTLSamplerState> FirePass::sampler(bool smooth, bool repeat) {
    __strong id<MTLSamplerState>& s = samplers_[smooth][repeat];
    if (!s) {
        MTLSamplerDescriptor* d = [MTLSamplerDescriptor new];
        d.minFilter = d.magFilter = smooth ? MTLSamplerMinMagFilterLinear : MTLSamplerMinMagFilterNearest;
        d.mipFilter = smooth ? MTLSamplerMipFilterLinear : MTLSamplerMipFilterNotMipmapped;
        d.sAddressMode = d.tAddressMode = repeat ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
        s = [device_ newSamplerStateWithDescriptor:d];
    }

    return s;
}

// The key of a pipeline: the vertex format, BC4, mask and blend (a mask's draws have no blend of their own)
u32 FirePass::pipelineKey(LyN::FIRe::VertexFormat format, const LyN::FIRe::DrawState& s, bool mask) {
    const bool bc4 = !mask && s.textureBc4;
    const u32 blend = mask ? 0xFF : u32(s.blend);
    return u32(format) | u32(bc4) << 2 | u32(mask) << 3 | blend << 4;
}

bool FirePass::pipelineMade(LyN::FIRe::VertexFormat format, const LyN::FIRe::DrawState& s, bool mask) const {
    return pipelines_.count(pipelineKey(format, s, mask)) != 0;
}

// The shader table (obj+0xAC, 0x4C1910): a draw's technique and defines by its vertex format
// (tech_FireBasicTexUVGen for 0 and 2, tech_FireBasicTex for 1 and 3; the vertex inputs by
// format), FIRE_USE_TEX | FIRE_USE_COLOR always, FIRE_USE_MULT_ALPHABLEND for the multiply blend
// (its shader byte 8), TEX_IN_BC4 for a BC4 texture; a mask's draws take no defines and write no
// colour. And its blend state (+0x3C0, 0x4C1EA0; separate alpha never on).
id<MTLRenderPipelineState> FirePass::pipeline(LyN::FIRe::VertexFormat format, const LyN::FIRe::DrawState& s,
                                              bool mask) {
    const bool uvGen = format == LyN::FIRe::VertexFormat::XY || format == LyN::FIRe::VertexFormat::XYColor;
    const bool uvInput = !uvGen;
    const bool colorInput = format == LyN::FIRe::VertexFormat::XYColor || format == LyN::FIRe::VertexFormat::XYUVColor;
    const bool defines = !mask;
    const bool bc4 = defines && s.textureBc4, multiply = defines && s.blend == LyN::FIRe::BlendMode::Multiply;
    const u32 key = pipelineKey(format, s, mask);
    auto it = pipelines_.find(key);

    if (it != pipelines_.end()) return it->second;
    const auto compileStart = std::chrono::steady_clock::now();

    MTLFunctionConstantValues* cv = [MTLFunctionConstantValues new];
    [cv setConstantValue:&defines type:MTLDataTypeBool atIndex:0];  // FIRE_USE_TEX
    [cv setConstantValue:&defines type:MTLDataTypeBool atIndex:1];  // FIRE_USE_COLOR
    [cv setConstantValue:&uvInput type:MTLDataTypeBool atIndex:2];
    [cv setConstantValue:&colorInput type:MTLDataTypeBool atIndex:3];
    [cv setConstantValue:&multiply type:MTLDataTypeBool atIndex:4];
    [cv setConstantValue:&bc4 type:MTLDataTypeBool atIndex:5];
    NSError* error = nil;
    id<MTLFunction> vs = [library_ newFunctionWithName:uvGen ? @"VS_FireBasicTexUVGen" : @"VS_FireBasicTex"
                                        constantValues:cv
                                                 error:&error];
    id<MTLFunction> fs = vs ? [library_ newFunctionWithName:@"PS_FireBasicTex" constantValues:cv error:&error] : nil;

    if (!vs || !fs) {
        LOG_ERROR("fire: shader: %s", error.localizedDescription.UTF8String);
        return pipelines_[key] = nil;
    }

    MTLVertexDescriptor* vd = [MTLVertexDescriptor new];  // the vertex declarations (+0x24C, +0x19C)
    vd.attributes[0].format = MTLVertexFormatFloat2;
    vd.attributes[0].offset = 0;
    vd.attributes[0].bufferIndex = 0;
    if (uvInput) {
        vd.attributes[1].format = MTLVertexFormatFloat2;
        vd.attributes[1].offset = 8;
        vd.attributes[1].bufferIndex = 0;
    }

    if (colorInput) {  // a D3DCOLOR
        vd.attributes[2].format = MTLVertexFormatUChar4Normalized_BGRA;
        vd.attributes[2].offset = uvInput ? 16 : 8;
        vd.attributes[2].bufferIndex = 0;
    }

    vd.layouts[0].stride = vertexSize(format);
    MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = vs;
    pd.fragmentFunction = fs;
    pd.vertexDescriptor = vd;
    pd.colorAttachments[0].pixelFormat = MTLPixelFormat(Renderer::kColorFormat);
    pd.stencilAttachmentPixelFormat = MTLPixelFormatStencil8;
    auto* c = pd.colorAttachments[0];
    auto factors = [&](MTLBlendOperation op, MTLBlendFactor src, MTLBlendFactor dst) {
        c.blendingEnabled = YES;
        c.rgbBlendOperation = c.alphaBlendOperation = op;
        c.sourceRGBBlendFactor = c.sourceAlphaBlendFactor = src;
        c.destinationRGBBlendFactor = c.destinationAlphaBlendFactor = dst;
    };

    using B = LyN::FIRe::BlendMode;
    if (mask) {
        c.writeMask = MTLColorWriteMaskNone;  // global blend 0x14
    } else if (s.blend == B::Normal) {
        factors(MTLBlendOperationAdd, MTLBlendFactorSourceAlpha, MTLBlendFactorOneMinusSourceAlpha);
    } else if (s.blend == B::Darken) {
        factors(MTLBlendOperationMin, MTLBlendFactorOne, MTLBlendFactorOne);
    } else if (s.blend == B::Multiply) {
        factors(MTLBlendOperationAdd, MTLBlendFactorDestinationColor, MTLBlendFactorZero);
    } else if (s.blend == B::Lighten) {
        factors(MTLBlendOperationMax, MTLBlendFactorOne, MTLBlendFactorOne);
    } else if (s.blend == B::Add) {
        factors(MTLBlendOperationAdd, MTLBlendFactorSourceAlpha, MTLBlendFactorOne);
    } else if (s.blend == B::Subtract) {
        factors(MTLBlendOperationReverseSubtract, MTLBlendFactorSourceAlpha, MTLBlendFactorOne);
    } else {
        // the modes without a state of their own fall back on +0x3F8: BLENDFACTOR / ONE with the
        // factor 0xFFFF7F00 (set in flush), dst + src x (1, 0.5, 0, 1)
        factors(MTLBlendOperationAdd, MTLBlendFactorBlendColor, MTLBlendFactorOne);
    }

    id<MTLRenderPipelineState> p = [device_ newRenderPipelineStateWithDescriptor:pd error:&error];
    if (Gear::switchGet("ZD_CPU_PROFILE"))
        LOG_INFO("ZD_CPU_PROFILE FIRe pipeline key %08X (%s): %.1f ms", key, preparing_ ? "prepared" : "made at a draw",
                 std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - compileStart).count());
    if (!p) LOG_ERROR("fire: pipeline: %s", error.localizedDescription.UTF8String);

    return pipelines_[key] = p;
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
    for (const Wanted& w : kWanted) {
        LyN::FIRe::DrawState s;
        s.textureBc4 = w.bc4;
        s.blend = w.blend;
        if (pipelineMade(w.format, s, w.mask)) continue;
        preparing_ = true;
        pipeline(w.format, s, w.mask);
        preparing_ = false;

        return false;
    }

    return true;
}

void FirePass::encode(id<MTLCommandBuffer> cb, id<MTLTexture> target, u32 w, u32 h, u32 ratio,
                      LyN::FIRe::Player& player, const f32 rect[4], const f32* clip, u64 frame) {
    cb_ = cb;
    frame_ = frame;
    target_ = target;
    width_ = w;
    height_ = h;

    // The display: the render device's size for the game's ratio (0x4C1620), which the view's rectangle
    // (the whole target here, the viewport's size) is stretched over (flush)
    // (ZD_FIRE_DISPLAY_RATIO=0, diagnostic: the display at the target's size, the engine's old layout)
    static const char* overrideRatio = Gear::switchGet("ZD_FIRE_DISPLAY_RATIO");
    LyN::FIRe::fireDisplaySize(overrideRatio ? u32(std::atoi(overrideRatio)) : ratio, w, h, w, h, displayWidth_,
                               displayHeight_);
    if (Gear::switchGet("ZD_LOG_FIRE_DISPLAY"))
        LOG_INFO("fire display ratio %u: %ux%u over target %ux%u", ratio, displayWidth_, displayHeight_, w, h);

    // The view's rectangle in pixels (0x48CDA0: each edge size x r + 0.5 rounded to the nearest, ties to
    // even, as the x87 store does: 0 for 0, kept in the target)
    auto edge = [](f32 r, u32 size) { return u32(std::clamp(std::lrint(f64(size) * r + 0.5), 0l, long(size))); };
    const u32 left = edge(rect[0], w), top = edge(rect[1], h);
    const u32 right = edge(rect[0] + rect[2], w), bottom = edge(rect[1] + rect[3], h);

    rect_[0] = left;
    rect_[1] = top;
    rect_[2] = right > left ? right - left : 0;
    rect_[3] = bottom > top ? bottom - top : 0;
    scissor_ = {rect_[0], rect_[1], rect_[2], rect_[3]};
    if (clip) {
        const u32 x = std::max(left, edge(clip[0], w));
        const u32 y = std::max(top, edge(clip[1], h));
        const u32 xEnd = std::min(right, edge(clip[0] + clip[2], w));
        const u32 yEnd = std::min(bottom, edge(clip[1] + clip[3], h));

        scissor_ = {x, y, xEnd > x ? xEnd - x : 0, yEnd > y ? yEnd - y : 0};
    }

    smoothAll_ = (player.flags() & 4) != 0;
    if (!stencil_ || stencil_.width != w || stencil_.height != h) {
        MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatStencil8
                                                                                     width:w
                                                                                    height:h
                                                                                 mipmapped:NO];

        d.usage = MTLTextureUsageRenderTarget;
        d.storageMode = MTLStorageModePrivate;
        stencil_ = [device_ newTextureWithDescriptor:d];
    }

    player.draw(*this);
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
    reference_ = 0x7F;
    clearPending_ = false;
}

void FirePass::drawTriangles(const LyN::FIRe::DrawState& s, LyN::FIRe::VertexFormat format, const void* vertices,
                             u32 count) {
    if (!count) return;
    const size_t bytes = size_t(count) * vertexSize(format);
    const size_t offset = vertices_.size();
    vertices_.resize(offset + bytes);
    std::memcpy(vertices_.data() + offset, vertices, bytes);

    // a further mask's triangles test the reference NextNestedMask had before it raised it
    const u8 ref = u8(stencilMode_ == kIncrement ? reference_ - 1 : reference_);
    commands_.push_back({s, format, offset, count, stencilMode_, ref, std::exchange(clearPending_, false)});
}

// BeginSubmitMask (0x4C1440): the reference up by one, the stencil cleared on a frame's first mask
// and when the reference passes 0xFF (back to 0x80); the mask's triangles REPLACE it, colour off
void FirePass::beginSubmitMask() {
    if (reference_ == 0x7F || reference_ >= 0xFF) {
        clearPending_ = true;
        reference_ = 0x80;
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
    id<MTLBuffer> vb = buffers_.take(device_, frame_, vertices_.data(), vertices_.size());

    // A pass with its stencil cleared at the start
    auto begin = [&](bool clear) {
        finish();
        MTLRenderPassDescriptor* p = [MTLRenderPassDescriptor renderPassDescriptor];
        p.colorAttachments[0].texture = target_;
        p.colorAttachments[0].loadAction = MTLLoadActionLoad;
        p.colorAttachments[0].storeAction = MTLStoreActionStore;
        p.stencilAttachment.texture = stencil_;
        p.stencilAttachment.loadAction = clear ? MTLLoadActionClear : MTLLoadActionLoad;
        p.stencilAttachment.clearStencil = 0;
        p.stencilAttachment.storeAction = MTLStoreActionStore;
        encoder_ = [cb_ renderCommandEncoderWithDescriptor:p];
        encoderTarget_ = target_;
        encoder_.label = @"fire";

        // the view's rectangle: K3D keeps the viewport the whole target and scissors to it (0x4772B0)
        [encoder_ setScissorRect:scissor_];
        EncoderState::of(encoder_).cullMode(MTLCullModeNone);             // CULLMODE NONE (0x4AB820)
        [encoder_ setBlendColorRed:1 green:127.0f / 255 blue:0 alpha:1];  // D3DRS_BLENDFACTOR 0xFFFF7F00
    };

    // The display's pass is the one still open from the frame's previous display when this display's first
    // draws (up to its first stencil clear) use no stencil: the clear at the start of a pass can't then be seen,
    // so the draws go on in the open pass. The colour is loaded from and stored to the same target either way,
    // so the pixels are the same.
    bool stencilUnseen = true;
    for (const Command& c : commands_) {
        if (c.clearStencil) break;
        stencilUnseen &= c.stencil == kNone;
    }

    bool cleanPass = false;  // the pass has no draw yet and its stencil is cleared
    if (encoder_ && encoderTarget_ == target_ && stencilUnseen) {
        [encoder_ setScissorRect:scissor_];  // this display's view rectangle
    } else {
        begin(true);
        cleanPass = true;
    }

    // the display's pixels to clip space: an orthographic projection of the display (0xB63A40;
    // its half-pixel offset is D3D9's pixel centres, none on Metal) into the view's rectangle
    // (0x4C0800 from the display entry's rectangle: a display pixel p at the rectangle's left + p x
    // its width / the display's, 0x4C1620's size)
    const f32 sx = f32(rect_[2]) / f32(displayWidth_), sy = f32(rect_[3]) / f32(displayHeight_);
    const f32 kx = 2.0f * sx / width_, ky = -2.0f * sy / height_;
    const f32 bx = 2.0f * f32(rect_[0]) / width_ - 1.0f, by = 1.0f - 2.0f * f32(rect_[1]) / height_;

    for (const Command& c : commands_) {
        if (c.clearStencil && !cleanPass) {
            begin(true);
            cleanPass = true;
        }

        const LyN::FIRe::DrawState& s = c.state;
        const bool mask = c.stencil == kReplace || c.stencil == kIncrement;
        id<MTLRenderPipelineState> pipe = pipeline(c.format, s, mask);

        if (!pipe) continue;
        id<MTLTexture> tex = s.ramp ? rampTexture(*s.ramp) : s.texture ? textures_(s.texture) : white_;
        if (!tex) continue;  // [I] a texture that didn't load: the draw is skipped
        FireConst k{};
        const LyN::FIRe::Affine& m = s.matrix;
        affine4x4(kx * m.a, ky * m.b, kx * m.c, ky * m.d, kx * m.tx + bx, ky * m.ty + by, k.wvp);
        const LyN::FIRe::Affine& u = s.uvMatrix;
        affine4x4(u.a, u.b, u.c, u.d, u.tx, u.ty, k.uv);
        for (int i = 0; i < 4; i++) {
            k.colorTransformMul[i] = s.color[i] * s.mult[i];  // 0x4C0800: +0x50 x +0x60
            k.colorTransformAdd[i] = s.add[i];
        }

        EncoderState& state = EncoderState::of(encoder_);
        state.pipeline(pipe);
        state.depthStencil(stencilStates_[c.stencil]);
        state.stencilReference(c.reference);
        state.vertexBuffer(vb, c.offset, 0);
        [encoder_ setVertexBytes:&k length:sizeof(k) atIndex:1];
        [encoder_ setFragmentBytes:&k length:sizeof(k) atIndex:1];
        state.fragmentTexture(tex, 0);
        state.fragmentSampler(sampler(s.smooth || smoothAll_, s.repeat), 0);
        [encoder_ drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:c.count];
        cleanPass = false;
    }

    commands_.clear();
    vertices_.clear();
}

// The players over the finished frame, one display each in order: after the post chain and the
// debug overlays, into its output, as the exe draws its HUD players after 0x4B8BE0's post chain
// and the cinematic bars (0x47FD00 -> 0x4C1050 -> 0x62A6D0)
void Renderer::Impl::encodeFire(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h,
                                const std::vector<LyN::FIRe::Player*>& players, const f32 rect[4], const f32* clip) {
    FirePass& fire = fireDevice();
    for (LyN::FIRe::Player* p : players)
        fire.encode(cb, output.colorAttachments[0].texture, w, h, LyN::K3D::renderGlobals().ratio, *p, rect, clip,
                    shFrameStamp);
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

namespace {

struct StrGlyphUniform {
    f32 rect[4];
    f32 uv[4];
    f32 color[4];
    f32 viewport[2];
};

}  // namespace

void Renderer::Impl::encodeStr(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h, u32 viewport,
                               const f32 rect[4]) {
    // 0x4AA9A0 selects a viewport and sorts its entries by +0x16 order.
    // The main renderer is viewport zero; a later display entry draws its own (the controller's
    // pointer, 0x10198190, is viewport 3's) in its view's rectangle (Renderer::setDisplays).
    // An entry whose time ran out in this frame's count (0x4AAF70) is drawn once more (flag 8), by
    // each display that draws its viewport
    const auto& entries = LyN::Strings::system().entries();
    const auto& sources = LyN::Strings::system().sources();
    if (!assets || sources.empty()) return;
    std::vector<const LyN::Strings::Entry*> selected;
    for (const auto& e : entries)
        if ((e.displayed || e.expiring) && e.viewport == viewport && !e.threeD) selected.push_back(&e);
    if (selected.empty()) return;
    std::stable_sort(selected.begin(), selected.end(),
                     [](const auto* a, const auto* b) { return a->order < b->order; });
    if (!strPipeline)
        strPipeline = makePipeline(fn("material/str_text", "VS_STR"), fn("material/str_text", "PS_STR"),
                                   {MTLPixelFormat(kColorFormat)}, MTLPixelFormatInvalid, nil, true);

    // 0x4AA9A0(view,1,0) marks 2D descriptors with flag 1; 0x48E0D0
    // retains it on their batch. 0x48DF00 skips them until the final
    // 0x47F5E0 flush, after post-processing and FIRe, into the window target.
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output.colorAttachments[0].texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, "STR text");

    // The view's rectangle in pixels (0x48CDA0's edges, as FIRe's): its scissor, and a display pixel
    // p at the rectangle's left + p x its width / the display's [I: the 2D batch's projection is
    // taken as FIRe's, 0x4C0800]
    auto edge = [](f32 r, u32 size) { return u32(std::clamp(std::lrint(f64(size) * r + 0.5), 0l, long(size))); };
    const u32 left = edge(rect[0], w), top = edge(rect[1], h);
    const u32 right = std::max(edge(rect[0] + rect[2], w), left), bottom = std::max(edge(rect[1] + rect[3], h), top);
    const f32 sx = f32(right - left) / f32(w), sy = f32(bottom - top) / f32(h);

    [enc setScissorRect:(MTLScissorRect){left, top, right - left, bottom - top}];
    [enc setRenderPipelineState:strPipeline];
    [enc setFragmentSamplerState:clampSampler atIndex:0];
    for (const LyN::Strings::Entry* entry : selected) {
        const LyN::Strings::TextLayout laid = LyN::Strings::layout(*entry, sources, w, h);
        for (const LyN::Strings::GlyphQuad& q : laid.glyphs) {
            id<MTLTexture> tex = rawTexture(q.textureKey, *assets);
            if (!tex || q.width <= 0 || q.height <= 0) continue;

            // The glyph's packed colour goes into the quad's vertices as it is (0x48E770: the vertex's
            // +0x14), whose colour 0 the engine's type table declares UBYTE4N (0x5BA940; docs/formats/
            // lighting.md, The GPU vertex data): bytes red, green, blue, alpha, so the low byte is red
            // (/C's 0x0000FF, the controller's pressed "/CFF0000FF/+", draws red as in retail)
            const f32 alpha = f32((q.color >> 24) & 0xff) / 255.0f;
            StrGlyphUniform g = {
                {f32(left) + q.x * sx, f32(top) + q.y * sy, q.width * sx, q.height * sy},
                {q.u0, q.v0, q.u1, q.v1},
                {f32(q.color & 0xff) / 255.0f * q.colorMul[0], f32((q.color >> 8) & 0xff) / 255.0f * q.colorMul[1],
                 f32((q.color >> 16) & 0xff) / 255.0f * q.colorMul[2], std::min(alpha * q.colorMul[3], 1.0f)},
                {f32(w), f32(h)}};
            [enc setVertexBytes:&g length:sizeof(g) atIndex:0];
            [enc setFragmentTexture:tex atIndex:0];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6];
        }
    }

    [enc endEncoding];
}

// The animated TEX subtype-1 path (0x54E8E0 -> 0x4DA240) supplies Bink planes to
// the YCrCb conversion selected by 0x4B7B30. The decoded frame remains a normal
// material texture; only its contents change at the Bink frame cadence (0x6AFA10).
void Renderer::Impl::uploadVideoPlanes(VideoTexture& video, const LyN::Bink::Frame* frame) {
    if (!frame) return;
    const std::vector<u8>* pixels[4] = {&frame->y, &frame->v, &frame->u, &frame->a};
    for (int i = 0; i < 4; ++i) {
        if (pixels[i]->empty()) continue;
        const u32 width = i == 0 || i == 3 ? frame->width : (frame->width + 1) / 2;
        const u32 height = i == 0 || i == 3 ? frame->height : (frame->height + 1) / 2;
        if (!video.planes[i] || video.planes[i].width != width || video.planes[i].height != height) {
            MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm
                                                                                         width:width
                                                                                        height:height
                                                                                     mipmapped:NO];

            d.usage = MTLTextureUsageShaderRead;
            video.planes[i] = [device newTextureWithDescriptor:d];
        }

        [video.planes[i] replaceRegion:MTLRegionMake2D(0, 0, width, height)
                           mipmapLevel:0
                             withBytes:pixels[i]->data()
                           bytesPerRow:width];
    }
}

void Renderer::Impl::encodeFullScreenVideo(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h) {
    // 0x796900 uses the same Bink planes as a subtype-1 TEX but selects the
    // full-window target. 0x4B64B0 centers the clip at its native aspect.
    const LyN::Bink::Frame* frame = nullptr;
    for (const auto& event : eventVideoFrames)
        if (event.fullScreen && event.frame && event.display == 0) frame = event.frame;
    if (!frame || !w || !h) return;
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
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
    enc.label = @"Bink full-screen video";
    const double aspect = double(frame->width) / double(std::max(frame->height, 1u));
    const double width = std::min(double(w), double(h) * aspect);
    const double height = std::min(double(h), double(w) / aspect);

    [enc setViewport:MTLViewport{(double(w) - width) * 0.5, (double(h) - height) * 0.5, width, height, 0.0, 1.0}];
    [enc setRenderPipelineState:binkPass];
    for (NSUInteger i = 0; i < 4; ++i)
        [enc setFragmentTexture:fullScreenVideo.planes[i] ?: fullScreenVideo.planes[0] atIndex:i];
    [enc setFragmentSamplerState:clampSampler atIndex:0];
    const u32 hasAlpha = fullScreenVideo.planes[3] != nil;
    [enc setFragmentBytes:&hasAlpha length:sizeof(hasAlpha) atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
}

void Renderer::Impl::encodeBootImage(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h) {
    if (!bootImageKey || !assets || !w || !h) return;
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
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
    enc.label = @"BootSequence LaunchScreen.tex";

    // 0xBC1F10 fits the 16:9 image in the window and leaves black around it. [I, T114] The
    // flipped V and the fit at other aspect ratios aren't traced past 0x480D90/0x48DB00.
    constexpr double aspect = 16.0 / 9.0;
    const double width = std::min(double(w), double(h) * aspect);
    const double height = std::min(double(h), double(w) / aspect);

    [enc setViewport:MTLViewport{(double(w) - width) * 0.5, (double(h) - height) * 0.5, width, height, 0.0, 1.0}];
    [enc setRenderPipelineState:bootImagePass];
    [enc setFragmentTexture:source atIndex:0];
    [enc setFragmentSamplerState:clampSampler atIndex:0];
    [enc setFragmentBytes:&bootImageAlpha length:sizeof(bootImageAlpha) atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
}

void Renderer::Impl::encodeVideo(id<MTLCommandBuffer> cb) {
    for (auto& [key, video] : videoTextures) {
        if (!video.dirty || !video.rgb || !video.planes[0] || !video.planes[1] || !video.planes[2]) continue;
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
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:pass];
        enc.label = @"Bink animated texture";
        [enc setRenderPipelineState:binkTexturePass];
        for (NSUInteger i = 0; i < 4; ++i) [enc setFragmentTexture:video.planes[i] ?: video.planes[0] atIndex:i];
        [enc setFragmentSamplerState:clampSampler atIndex:0];
        u32 hasAlpha = video.planes[3] != nil;
        [enc setFragmentBytes:&hasAlpha length:sizeof(hasAlpha) atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
        video.dirty = false;
    }
}

}  // namespace Host::Render
