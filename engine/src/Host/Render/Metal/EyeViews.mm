// Renderer::drawEyes (a ZD_VR build): the frame's 3D view drawn once per eye of a headset. It is encode's frame without the
// window's layout and its 2D layers (FIRe, STR, the later display entries, the border, the overlays). Ours, not the game's.
#include "Render/Metal/RendererImpl.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iterator>
#include <utility>

#include "Abi/Input.h"
#include "Render/EyeView.h"
#include "Render/Metal/PixelFormatMetal.h"

namespace Host::Render {
namespace {

constexpr u32 kHandViewWidth = 960, kHandViewHeight = 600;  // the scanner's camera's picture, the shape of its screen
constexpr u32 kScopeViewSize = 512;  // the scope's
constexpr f32 kPadMargin = io::kPadMargin;
constexpr f32 kPadInside[4] = {kPadMargin, kPadMargin, 1 - 2 * kPadMargin, 1 - 2 * kPadMargin};
constexpr f32 kPadTabHalfWidth = 0.13f;  // of the screen's width

// The game's scope model's textures, T_weaponCrossbowLensIronSight_DA.tex and T_weaponCrossbowLensIronSight01_DA.tex
constexpr u32 kScopeGlass = 0xC5D0022A, kScopeChevron = 0xC5D002AB;

void mipmapsMake(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output) {
    id<MTLTexture> image = output.colorAttachments[0].texture;
    if (image.mipmapLevelCount < 2) return;
    id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
    [blit generateMipmapsForTexture:image];
    [blit endEncoding];
}

}  // namespace

FrameStats Renderer::Impl::encodeEyes(const EyeView (&eyes)[2], f32 scale, const Platform::FrameTarget& hud,
                                      const Platform::FrameTarget& handScreen, const EyeDrawn& eyeDrawn) {
    FrameStats stats;
    id<MTLCommandBuffer> commandBuffer = (__bridge id<MTLCommandBuffer>)eyes[0].target.commandBuffer.native;
    const auto scaled = [scale](u32 size) { return std::max(u32(std::lround(f32(size) * scale)) & ~1u, 2u); };
    const u32 width = scaled(eyes[0].target.width);
    const u32 height = scaled(eyes[0].target.height);

    encodeVideo(commandBuffer);
    const auto cpuStart = std::chrono::steady_clock::now();
    profiler = debug.profile ? profilerStore.get() : nullptr;
    if (profiler) profiler->beginFrame();
    ++shFrameStamp;
    ensureTargets(width, height);
    collectLightItems();
    encodeHud(hud);  // before the eyes, which show it

    if (!gammaTarget || gammaTarget.width != width || gammaTarget.height != height) {
        MTLTextureDescriptor* descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:metalPixelFormat(kColorFormat)
                                                               width:width
                                                              height:height
                                                           mipmapped:NO];
        descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
        descriptor.storageMode = MTLStorageModePrivate;
        gammaTarget = [device newTextureWithDescriptor:descriptor];
    }

    // The remanence keeps one history a view, and the occluders' test takes a centred projection: neither fits an eye
    const bool savedRemanence = debug.noRemanence;
    const bool savedOccluders = debug.occluders;
    debug.noRemanence = true;
    debug.occluders = false;

    const u32 firstFrame = frameIndex;
    for (int eye = 0; eye < 2; ++eye) {
        frameIndex = firstFrame;  // the same noise in both eyes
        MTLRenderPassDescriptor* scene = [MTLRenderPassDescriptor renderPassDescriptor];
        scene.colorAttachments[0].texture = gammaTarget;
        scene.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        scene.colorAttachments[0].storeAction = MTLStoreActionStore;

        // The second eye is a later view of the same frame: the spot shadow maps and the run-time visuals are the first's
        eyeView = true;
        encodeView(commandBuffer, scene, eyes[eye].camera, width, height, eye == 1, stats);
        eyeView = false;

        MTLRenderPassDescriptor* output = (__bridge MTLRenderPassDescriptor*)eyes[eye].target.pass.native;
        encodeEyeResolve(commandBuffer, output, eyes[eye].target.width, eyes[eye].target.height);
        const Gear::Mat4 worldToClip =
            eyes[eye].camera.projection(f32(width) / f32(height), clipNear, clipFar) * eyes[eye].camera.view();
        encodeStr(commandBuffer, output, eyes[eye].target.width, eyes[eye].target.height, u32(io::kWorldTextViewport),
                  kFullRect, nullptr, nullptr, &worldToClip);
        eyeDrawn(eye, worldToClip, (__bridge void*)eyeDepth);
    }

    // Last, with the shadow maps and the visuals the eyes made: the eyes show the picture of the frame before
    for (const Display& display : displays)
        if (display.handScreen && display.handScreen->map)
            encodePadScreen(display, handScreen, stats);
        else if (display.handScreen)
            encodeHandScreen(display, handScreen, stats);

    debug.noRemanence = savedRemanence;
    debug.occluders = savedOccluders;
    if (profiler)
        profiler->endFrame(commandBuffer,
                           std::chrono::duration<f64, std::milli>(std::chrono::steady_clock::now() - cpuStart).count());
    return stats;
}

// gammaTarget and the view's depth at the size of the eye's image
void Renderer::Impl::encodeEyeResolve(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 width,
                                      u32 height) {
    if (!eyeResolvePass) {
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = [shaderLibrary("core/utils") newFunctionWithName:@"vs_Copy"];
        descriptor.fragmentFunction = [shaderLibrary("zd/core/eye_resolve") newFunctionWithName:@"ps_EyeResolve"];
        descriptor.colorAttachments[0].pixelFormat = metalPixelFormat(kColorFormat);
        descriptor.depthAttachmentPixelFormat = metalPixelFormat(kDepthFormat);
        NSError* error = nil;
        eyeResolvePass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!eyeResolvePass) {
            LOG_ERROR("eye pipeline: %s", error.localizedDescription.UTF8String);
            return;
        }

        MTLDepthStencilDescriptor* depth = [MTLDepthStencilDescriptor new];
        depth.depthCompareFunction = MTLCompareFunctionAlways;
        depth.depthWriteEnabled = YES;
        eyeResolveDepth = [device newDepthStencilStateWithDescriptor:depth];
    }

    if (!eyeDepth || eyeDepth.width != width || eyeDepth.height != height)
        eyeDepth = makeTarget(metalPixelFormat(kDepthFormat), width, height);
    MTLRenderPassDescriptor* pass = [output copy];
    pass.depthAttachment.texture = eyeDepth;
    pass.depthAttachment.loadAction = MTLLoadActionDontCare;
    pass.depthAttachment.storeAction = MTLStoreActionStore;
    const f32 uniforms[4] = {f32(gammaTarget.width), f32(gammaTarget.height), 1.0f / displayGamma, 0};
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "vr: eye");
    [encoder setRenderPipelineState:eyeResolvePass];
    [encoder setDepthStencilState:eyeResolveDepth];
    [encoder setFragmentBytes:uniforms length:sizeof(uniforms) atIndex:0];
    [encoder setFragmentTexture:gammaTarget atIndex:0];
    [encoder setFragmentTexture:depthRT atIndex:1];
    [encoder setFragmentSamplerState:clampSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

// The HUD on a transparent image (16:9, premultiplied colours): the 2D layers in encode's order. The minimap's
// geometry is left out, as its view draws opaque over the whole rectangle: with the pad on, it is on the pad's screen
void Renderer::Impl::encodeHud(const Platform::FrameTarget& target) {
    id<MTLCommandBuffer> commandBuffer = (__bridge id<MTLCommandBuffer>)target.commandBuffer.native;
    MTLRenderPassDescriptor* output = (__bridge MTLRenderPassDescriptor*)target.pass.native;
    MTLRenderPassDescriptor* clear = [output copy];
    clear.colorAttachments[0].loadAction = MTLLoadActionClear;
    clear.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 0);
    [beginPass(commandBuffer, clear, "vr: hud") endEncoding];

    static constexpr f32 kWhole[4] = {0, 0, 1, 1};
    if (!fireRecorded.empty())
        encodeFire(commandBuffer, output, target.width, target.height, fireRecorded, kWhole, nullptr, nullptr);
    encodeStr(commandBuffer, output, target.width, target.height, 0, kWhole, nullptr, nullptr);
    for (const Renderer::Display& display : displays) {
        if (display.handScreen) continue;
        if (!display.fireRecorded.empty())
            encodeFire(commandBuffer, output, target.width, target.height, display.fireRecorded, display.rect, nullptr,
                       nullptr);
        encodeStr(commandBuffer, output, target.width, target.height, display.strViewport, display.rect, nullptr,
                  nullptr);
    }

    mipmapsMake(commandBuffer, output);
}

// The scanner's camera's view with the lights and without the post chain, and its movie over it; or the scope's view, which
// is an eye's through a lens: with the post chain
void Renderer::Impl::encodeHandScreen(const Display& display, const Platform::FrameTarget& target, FrameStats& stats) {
    id<MTLCommandBuffer> commandBuffer = (__bridge id<MTLCommandBuffer>)target.commandBuffer.native;
    MTLRenderPassDescriptor* output = (__bridge MTLRenderPassDescriptor*)target.pass.native;
    const bool scope = display.handScreen->round;
    id<MTLRenderPipelineState> __strong& pass = scope ? scopeScreenPass : handScreenPass;
    if (!pass) {
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = [shaderLibrary("core/utils") newFunctionWithName:@"vs_Copy"];
        descriptor.fragmentFunction =
            [shaderLibrary("zd/core/hand_screen") newFunctionWithName:scope ? @"ps_ScopeScreen" : @"ps_HandScreen"];
        descriptor.colorAttachments[0].pixelFormat = metalPixelFormat(kColorFormat);
        NSError* error = nil;
        pass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!pass) {
            LOG_ERROR("hand screen pipeline: %s", error.localizedDescription.UTF8String);
            return;
        }
    }

    const u32 width = scope ? kScopeViewSize : kHandViewWidth, height = scope ? kScopeViewSize : kHandViewHeight;
    handTargetsSwap();
    ensureTargets(width, height);
    if (scope) {
        if (!scopeTarget) scopeTarget = makeTarget(metalPixelFormat(kColorFormat), width, height);
        MTLRenderPassDescriptor* scene = [MTLRenderPassDescriptor renderPassDescriptor];
        scene.colorAttachments[0].texture = scopeTarget;
        scene.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        scene.colorAttachments[0].storeAction = MTLStoreActionStore;
        eyeView = true;
        encodeView(commandBuffer, scene, display.camera, width, height, true, stats);
        eyeView = false;
    } else {
        viewWithoutPost = true;
        encodeView(commandBuffer, nil, display.camera, width, height, true, stats);
        viewWithoutPost = false;
    }

    const f32 inverse = 1.0f / displayGamma;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, output, "vr: hand screen");
    [encoder setRenderPipelineState:pass];
    [encoder setFragmentBytes:&inverse length:sizeof(inverse) atIndex:0];
    [encoder setFragmentTexture:scope ? scopeTarget : sceneRT atIndex:0];
    if (scope && assets) {
        [encoder setFragmentTexture:texture(kScopeGlass, *assets) atIndex:1];
        [encoder setFragmentTexture:texture(kScopeChevron, *assets) atIndex:2];
    }

    [encoder setFragmentSamplerState:clampSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    handTargetsSwap();

    if (scope) {  // no prompts and no HUD
        mipmapsMake(commandBuffer, output);
        return;
    }

    const Gear::Mat4 worldToClip =
        display.camera.projection(f32(width) / f32(height), clipNear, clipFar) * display.camera.view();
    encodeStr(commandBuffer, output, target.width, target.height, u32(io::kWorldTextViewport), kFullRect, nullptr,
              nullptr, &worldToClip);
    static constexpr f32 kWhole[4] = {0, 0, 1, 1};
    if (!display.fireRecorded.empty())
        encodeFire(commandBuffer, output, target.width, target.height, display.fireRecorded, kWhole, nullptr, nullptr);
    mipmapsMake(commandBuffer, output);
}

// The backpack's tab on the pad's screen
void Renderer::Impl::encodePadTab(id<MTLCommandBuffer> commandBuffer, const Platform::FrameTarget& target,
                                  const Display::HandScreen& screen, std::span<const FireRecording> word) {
    MTLRenderPassDescriptor* output = (__bridge MTLRenderPassDescriptor*)target.pass.native;
    if (!padTabPass) {
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = [shaderLibrary("core/utils") newFunctionWithName:@"vs_Copy"];
        descriptor.fragmentFunction = [shaderLibrary("zd/core/hand_screen") newFunctionWithName:@"ps_PadTab"];
        descriptor.colorAttachments[0].pixelFormat = metalPixelFormat(kColorFormat);
        descriptor.colorAttachments[0].blendingEnabled = YES;
        descriptor.colorAttachments[0].sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        descriptor.colorAttachments[0].destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        descriptor.colorAttachments[0].sourceAlphaBlendFactor = MTLBlendFactorOne;
        descriptor.colorAttachments[0].destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        NSError* error = nil;
        padTabPass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!padTabPass) {
            LOG_ERROR("pad tab pipeline: %s", error.localizedDescription.UTF8String);
            return;
        }
    }

    MTLRenderPassDescriptor* over = [output copy];
    over.colorAttachments[0].loadAction = MTLLoadActionLoad;
    const f32 uniforms[4] = {1.0f / displayGamma, 0, kPadMargin, kPadMargin};
    const f32 sheet[8] = {
        0.5f, *screen.tab, kPadTabHalfWidth, io::kPadTabHeight * 0.5f, screen.slide, screen.tabBack ? 1.0f : 0.0f, 0,
        0};
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, over, "vr: pad tab");
    [encoder setRenderPipelineState:padTabPass];
    [encoder setFragmentBytes:uniforms length:sizeof(uniforms) atIndex:0];
    [encoder setFragmentBytes:sheet length:sizeof(sheet) atIndex:1];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    encodeFire(commandBuffer, output, target.width, target.height, word, kPadInside, nullptr, nullptr);
}

// The pad's: the minimap as the game's picture in picture has it (its view of the floor plans, its movie, its texts), on the
// pad's own ground instead of the TV's image. Without a view (jammed, or no map here) the ground alone
void Renderer::Impl::encodePadScreen(const Display& display, const Platform::FrameTarget& target, FrameStats& stats) {
    id<MTLCommandBuffer> commandBuffer = (__bridge id<MTLCommandBuffer>)target.commandBuffer.native;
    MTLRenderPassDescriptor* output = (__bridge MTLRenderPassDescriptor*)target.pass.native;
    if (!mapScreenPass || !padSheetPass) {
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = [shaderLibrary("core/utils") newFunctionWithName:@"vs_Copy"];
        descriptor.fragmentFunction = [shaderLibrary("zd/core/hand_screen") newFunctionWithName:@"ps_MapScreen"];
        descriptor.colorAttachments[0].pixelFormat = metalPixelFormat(kColorFormat);
        NSError* error = nil;
        mapScreenPass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!mapScreenPass) {
            LOG_ERROR("map screen pipeline: %s", error.localizedDescription.UTF8String);
            return;
        }

        descriptor.fragmentFunction = [shaderLibrary("zd/core/hand_screen") newFunctionWithName:@"ps_PadSheet"];
        padSheetPass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!padSheetPass) {
            LOG_ERROR("pad sheet pipeline: %s", error.localizedDescription.UTF8String);
            return;
        }
    }

    const u32 width = kHandViewWidth, height = kHandViewHeight;
    handTargetsSwap();
    ensureTargets(width, height);
    if (!mapTarget) mapTarget = makeTarget(metalPixelFormat(kColorFormat), width, height);
    if (display.scene) {
        eyeView = true;
        encodeLaterView(commandBuffer, display, display.camera, mapTarget, width, height, stats);
        eyeView = false;
    }

    // The map and the backpack each in its own picture: the map's last one stays while the backpack comes down over it
    const Display::HandScreen& screen = *display.handScreen;
    if (!padMap || padMap.width != target.width || padMap.height != target.height) {
        padMap = makeTarget(metalPixelFormat(kColorFormat), target.width, target.height);
        padMenu = makeTarget(metalPixelFormat(kColorFormat), target.width, target.height);
    }

    const f32 across = screen.menu ? io::kPadMenuAcross : 1.0f;
    const f32(&rect)[4] = display.rect;
    const f32 uniforms[4] = {1.0f / displayGamma, display.scene ? 1.0f : 0.0f, kPadMargin, kPadMargin};
    const f32 view[8] = {0.5f + (rect[0] - 0.5f) * across, rect[1], rect[2] * across, rect[3], 0, 0,
                         screen.menu ? 0.0f : 1.0f,        0};
    MTLRenderPassDescriptor* picture = [MTLRenderPassDescriptor renderPassDescriptor];
    picture.colorAttachments[0].texture = screen.menu ? padMenu : padMap;
    picture.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    picture.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, picture, "vr: pad picture");
    [encoder setRenderPipelineState:mapScreenPass];
    [encoder setFragmentBytes:uniforms length:sizeof(uniforms) atIndex:0];
    [encoder setFragmentBytes:view length:sizeof(view) atIndex:1];
    [encoder setFragmentTexture:mapTarget atIndex:0];
    [encoder setFragmentTexture:depthRT atIndex:3];
    [encoder setFragmentSamplerState:clampSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    handTargetsSwap();

    const f32 inside[4] = {0.5f - kPadInside[2] * across * 0.5f, kPadInside[1], kPadInside[2] * across, kPadInside[3]};
    const std::span<const FireRecording> players = display.fireRecorded;  // the tab's word is the last
    encodeFire(commandBuffer, picture, target.width, target.height,
               players.first(players.size() - (screen.tab ? 1 : 0)), inside, nullptr, nullptr);
    if (display.scene)
        encodeStr(commandBuffer, picture, target.width, target.height, display.strViewport, inside, nullptr, nullptr);

    const f32 sheet[8] = {0, 0, 1, 1, screen.slide, 0, 0, 0};
    encoder = beginPass(commandBuffer, output, "vr: pad screen");
    [encoder setRenderPipelineState:padSheetPass];
    [encoder setFragmentBytes:uniforms length:sizeof(uniforms) atIndex:0];
    [encoder setFragmentBytes:sheet length:sizeof(sheet) atIndex:1];
    [encoder setFragmentTexture:padMenu atIndex:0];
    [encoder setFragmentTexture:padMap atIndex:1];
    [encoder setFragmentSamplerState:clampSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];

    if (screen.tab) encodePadTab(commandBuffer, target, screen, players.last(1));
    mipmapsMake(commandBuffer, output);
}

void Renderer::Impl::encodeToneMap(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms) {
    MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    descriptor.colorAttachments[0].texture = sceneRT;
    descriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, descriptor, "vr: hand tone mapping");
    [encoder setRenderPipelineState:scenePass];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentTexture:hdrRT atIndex:0];
    [encoder setFragmentSamplerState:clampSampler atIndex:0];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
}

// Every target made at the view's size (ensureTargets, and those made at their use): remade each frame if one set served
// both sizes
void Renderer::Impl::handTargetsSwap() {
    id<MTLTexture> __strong* const targets[] = {
        &albedoRT,   &normalRT, &precompRT,      &lightParamsRT, &depthRT,      &stencilRT,  &hdrRT,
        &copyRT,     &smogRT,   &shaftRT,        &shaftTempRT,   &sceneDepthRT, &sceneRT,    &aaRT,
        &postRT,     &halfRT,   &dofRT,          &dofTempRT,     &zoomBlurRT,   &bloomRT[0], &bloomRT[1],
        &bloomRT[2], &lensRT,   &perturbationRT, &ldrBloomRT,    &aoPosRT,      &aoRT,       &aoTempRT,
        &aoResultRT, &sun.mask, &sun.miniShadow, &sun.miniEdge,  &zFixRT,
    };
    static_assert(std::size(targets) <= kHandTargets);
    for (size_t i = 0; i < std::size(targets); ++i) std::swap(*targets[i], handTargets[i]);
    std::swap(targetWidth, handTargetSizes[0]);
    std::swap(targetHeight, handTargetSizes[1]);
    std::swap(bloomWidth, handTargetSizes[2]);
    std::swap(bloomHeight, handTargetSizes[3]);
}

FrameStats Renderer::drawEyes(FrameSubmission& submission, const EyeView (&eyes)[2], f32 scale,
                              const Platform::FrameTarget& hud, const Platform::FrameTarget& handScreen,
                              const EyeDrawn& eyeDrawn) {
    const LyN::K3D::RenderGlobalsScope globals(submission.globals);
    impl_->apply(submission);
    const FrameStats stats = impl_->encodeEyes(eyes, scale, hud, handScreen, eyeDrawn);
    if (!submission.capturePath.empty())
        impl_->captureOutput((__bridge id<MTLCommandBuffer>)eyes[0].target.commandBuffer.native,
                             (__bridge MTLRenderPassDescriptor*)eyes[0].target.pass.native, submission.capturePath);
    return stats;
}

}  // namespace Host::Render
