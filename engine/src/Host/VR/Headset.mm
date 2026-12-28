#include "VR/Headset.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#import <Metal/Metal.h>

#define XR_USE_GRAPHICS_API_METAL
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Platform/MacOS/WindowQueue.h"
#include "Platform/Platform.h"
#include "Render/EyeView.h"
#include "VR/EyeCamera.h"

namespace Host::VR {
namespace {

constexpr int kEyes = 2;
constexpr f32 kPreviewEyeOffset = 0.032f;  // metres from the head's centre: half of a usual 64 mm
constexpr f32 kPreviewTanOuter = 1.1f;     // the preview's field of view, off-centre as a headset's is
constexpr f32 kPreviewTanInner = 0.9f;
constexpr f32 kSmallestScale = 0.25f;
constexpr f32 kLargestScale = 2.0f;
constexpr auto kRetryAfter = std::chrono::seconds(3);  // between two looks for a headset
constexpr auto kReportEvery = std::chrono::seconds(5);

f32 eyeScale() {
    const char* text = Gear::switchGet("ZD_VR_SCALE");
    const f32 scale = text ? f32(std::atof(text)) : 1.0f;
    return scale > 0 ? std::clamp(scale, kSmallestScale, kLargestScale) : 1.0f;
}

Platform::FrameTarget targetOf(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* pass, u32 width,
                               u32 height) {
    Platform::FrameTarget target;
    target.commandBuffer = {(__bridge void*)commandBuffer};
    target.pass = {(__bridge void*)pass};
    target.width = width;
    target.height = height;
    return target;
}

MTLRenderPassDescriptor* passInto(id<MTLTexture> texture) {
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    return pass;
}

// The runtime registered for the user (OXRSys Home writes ~/.config/openxr/1/active_runtime.json), which the loader does not
// find on macOS by itself; XR_RUNTIME_JSON names another
void nameRuntime() {
    if (std::getenv("XR_RUNTIME_JSON")) return;
    const char* home = std::getenv("HOME");
    if (!home) return;
    std::error_code error;
    const std::filesystem::path manifest =
        std::filesystem::canonical(std::filesystem::path(home) / ".config/openxr/1/active_runtime.json", error);
    if (!error) setenv("XR_RUNTIME_JSON", manifest.c_str(), 0);
}

EyePose poseOf(const XrView& view) {
    EyePose eye;
    eye.position = {view.pose.position.x, view.pose.position.y, view.pose.position.z};
    eye.orientation[0] = view.pose.orientation.x;
    eye.orientation[1] = view.pose.orientation.y;
    eye.orientation[2] = view.pose.orientation.z;
    eye.orientation[3] = view.pose.orientation.w;
    eye.tanLeft = std::tan(view.fov.angleLeft);
    eye.tanRight = std::tan(view.fov.angleRight);
    eye.tanUp = std::tan(view.fov.angleUp);
    eye.tanDown = std::tan(view.fov.angleDown);
    return eye;
}

}  // namespace

struct Headset::Impl {
    struct EyeImages {
        XrSwapchain swapchain = XR_NULL_HANDLE;
        std::vector<id<MTLTexture>>
            images;  // the runtime's sRGB images seen as plain 8-bit: the frame is encoded already
    };

    bool preview = false;
    bool givenUp = false;  // no runtime: the window alone from here on
    std::chrono::steady_clock::time_point nextTry{};

    XrInstance instance = XR_NULL_HANDLE;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    XrSession session = XR_NULL_HANDLE;
    XrSpace space = XR_NULL_HANDLE;
    bool running = false;
    EyeImages eyes[kEyes];
    u32 width = 0, height = 0;
    HeadOrigin origin;
    bool originSet = false;
    id<MTLTexture> previewImages[kEyes];

    // The frame rate line
    std::chrono::steady_clock::time_point reportStart{};
    u32 reportFrames = 0;
    std::atomic<u32> gpuFrames{0};
    std::atomic<u64> gpuMicroseconds{0};

    bool ok(XrResult result, const char* what) {
        if (XR_SUCCEEDED(result)) return true;
        char name[XR_MAX_RESULT_STRING_SIZE] = "";
        if (instance) xrResultToString(instance, result, name);
        LOG_ERROR("vr: %s failed: %s (%d)", what, name, int(result));
        return false;
    }

    bool createInstance() {
        nameRuntime();
        const char* extensions[] = {XR_KHR_METAL_ENABLE_EXTENSION_NAME};
        XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
        std::strncpy(info.applicationInfo.applicationName, "ZOMBI", XR_MAX_APPLICATION_NAME_SIZE - 1);
        info.applicationInfo.apiVersion = XR_API_VERSION_1_0;
        info.enabledExtensionCount = 1;
        info.enabledExtensionNames = extensions;
        if (!ok(xrCreateInstance(&info, &instance), "xrCreateInstance (is OXRSys registered?)")) {
            instance = XR_NULL_HANDLE;
            return false;
        }

        XrInstanceProperties properties{XR_TYPE_INSTANCE_PROPERTIES};
        xrGetInstanceProperties(instance, &properties);
        LOG_INFO("vr: runtime %s", properties.runtimeName);
        return true;
    }

    // The session, its space and the eyes' images. False when there is no headset yet
    bool createSession() {
        XrSystemGetInfo systemInfo{XR_TYPE_SYSTEM_GET_INFO};
        systemInfo.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
        const XrResult found = xrGetSystem(instance, &systemInfo, &system);
        if (found == XR_ERROR_FORM_FACTOR_UNAVAILABLE) return false;
        if (!ok(found, "xrGetSystem")) return false;

        PFN_xrGetMetalGraphicsRequirementsKHR requirementsOf = nullptr;
        if (!ok(xrGetInstanceProcAddr(instance, "xrGetMetalGraphicsRequirementsKHR",
                                      reinterpret_cast<PFN_xrVoidFunction*>(&requirementsOf)),
                "xrGetMetalGraphicsRequirementsKHR"))
            return false;
        XrGraphicsRequirementsMetalKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_METAL_KHR};
        if (!ok(requirementsOf(instance, system, &requirements), "xrGetMetalGraphicsRequirementsKHR")) return false;

        id<MTLCommandQueue> queue = Platform::windowQueue();
        if (!queue) return false;
        if (requirements.metalDevice && (__bridge id<MTLDevice>)requirements.metalDevice != queue.device)
            LOG_WARN("vr: the runtime asks for another GPU than the renderer's");

        XrGraphicsBindingMetalKHR binding{XR_TYPE_GRAPHICS_BINDING_METAL_KHR};
        binding.commandQueue = (__bridge void*)queue;
        XrSessionCreateInfo sessionInfo{XR_TYPE_SESSION_CREATE_INFO};
        sessionInfo.next = &binding;
        sessionInfo.systemId = system;
        if (!ok(xrCreateSession(instance, &sessionInfo, &session), "xrCreateSession")) {
            session = XR_NULL_HANDLE;
            return false;
        }

        XrReferenceSpaceCreateInfo spaceInfo{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
        spaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_LOCAL;
        spaceInfo.poseInReferenceSpace.orientation.w = 1;
        if (!ok(xrCreateReferenceSpace(session, &spaceInfo, &space), "xrCreateReferenceSpace") || !createImages()) {
            destroySession();
            return false;
        }

        return true;
    }

    bool createImages() {
        XrViewConfigurationView views[kEyes] = {{XR_TYPE_VIEW_CONFIGURATION_VIEW}, {XR_TYPE_VIEW_CONFIGURATION_VIEW}};
        u32 count = 0;
        if (!ok(xrEnumerateViewConfigurationViews(instance, system, XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO, kEyes,
                                                  &count, views),
                "xrEnumerateViewConfigurationViews"))
            return false;

        // The frame's colours are display-encoded: an sRGB image, written through a plain view of it
        u32 formatCount = 0;
        xrEnumerateSwapchainFormats(session, 0, &formatCount, nullptr);
        std::vector<int64_t> formats(formatCount);
        if (!ok(xrEnumerateSwapchainFormats(session, formatCount, &formatCount, formats.data()),
                "xrEnumerateSwapchainFormats"))
            return false;
        if (std::find(formats.begin(), formats.end(), int64_t(MTLPixelFormatBGRA8Unorm_sRGB)) == formats.end()) {
            LOG_ERROR("vr: the runtime has no BGRA8 sRGB images");
            return false;
        }

        const f32 scale = eyeScale();
        const auto sized = [scale](u32 size, u32 limit) {
            return std::min(u32(std::lround(f32(size) * scale)) & ~7u, limit);
        };
        width = sized(views[0].recommendedImageRectWidth, views[0].maxImageRectWidth);
        height = sized(views[0].recommendedImageRectHeight, views[0].maxImageRectHeight);

        for (EyeImages& eye : eyes) {
            XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
            info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT |
                              XR_SWAPCHAIN_USAGE_MUTABLE_FORMAT_BIT;
            info.format = MTLPixelFormatBGRA8Unorm_sRGB;
            info.sampleCount = info.faceCount = info.arraySize = info.mipCount = 1;
            info.width = width;
            info.height = height;
            if (!ok(xrCreateSwapchain(session, &info, &eye.swapchain), "xrCreateSwapchain")) return false;

            u32 imageCount = 0;
            xrEnumerateSwapchainImages(eye.swapchain, 0, &imageCount, nullptr);
            std::vector<XrSwapchainImageMetalKHR> images(imageCount, {XR_TYPE_SWAPCHAIN_IMAGE_METAL_KHR});
            if (!ok(xrEnumerateSwapchainImages(eye.swapchain, imageCount, &imageCount,
                                               reinterpret_cast<XrSwapchainImageBaseHeader*>(images.data())),
                    "xrEnumerateSwapchainImages"))
                return false;
            for (const XrSwapchainImageMetalKHR& image : images) {
                id<MTLTexture> plain =
                    [(__bridge id<MTLTexture>)image.texture newTextureViewWithPixelFormat:MTLPixelFormatBGRA8Unorm];
                if (!plain) {
                    LOG_ERROR("vr: the runtime's image can't be seen as BGRA8");
                    return false;
                }

                eye.images.push_back(plain);
            }
        }

        LOG_INFO("vr: %ux%u per eye", width, height);
        return true;
    }

    void destroySession() {
        for (EyeImages& eye : eyes) {
            eye.images.clear();
            if (eye.swapchain) xrDestroySwapchain(eye.swapchain);
            eye.swapchain = XR_NULL_HANDLE;
        }

        if (space) xrDestroySpace(space);
        if (session) xrDestroySession(session);
        space = XR_NULL_HANDLE;
        session = XR_NULL_HANDLE;
        running = originSet = false;
    }

    void pollEvents() {
        bool lost = false;
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        while (xrPollEvent(instance, &event) == XR_SUCCESS) {
            if (event.type == XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) originSet = false;  // recentred
            if (event.type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
                const XrSessionState state = reinterpret_cast<XrEventDataSessionStateChanged&>(event).state;
                LOG_INFO("vr: session state %d", int(state));
                if (state == XR_SESSION_STATE_READY) {
                    XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
                    begin.primaryViewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
                    running = ok(xrBeginSession(session, &begin), "xrBeginSession");
                    originSet = false;
                } else if (state == XR_SESSION_STATE_STOPPING) {
                    running = false;
                    ok(xrEndSession(session), "xrEndSession");
                } else if (state == XR_SESSION_STATE_EXITING || state == XR_SESSION_STATE_LOSS_PENDING) {
                    lost = true;
                }
            }

            event = {XR_TYPE_EVENT_DATA_BUFFER};
        }

        if (lost) {
            destroySession();
            nextTry = std::chrono::steady_clock::now() + kRetryAfter;
        }
    }

    // The session made or looked for again, its events read. True while the headset takes frames
    bool ready() {
        if (givenUp) return false;
        if (!instance && !createInstance()) {
            givenUp = true;
            return false;
        }

        if (!session) {
            const auto now = std::chrono::steady_clock::now();
            if (now < nextTry) return false;
            nextTry = now + kRetryAfter;
            if (!createSession()) return false;
        }

        pollEvents();
        return running;
    }

    void drawEyes(Render::Renderer& renderer, Render::FrameSubmission& submission, const EyePose (&poses)[kEyes],
                  id<MTLCommandBuffer> commandBuffer, id<MTLTexture> const (&images)[kEyes],
                  Render::FrameStats& stats) {
        if (!originSet) origin = headOriginOf(poses[0], poses[1]);
        originSet = true;

        MTLRenderPassDescriptor* const passes[kEyes] = {passInto(images[0]), passInto(images[1])};
        Render::EyeView views[kEyes];
        for (int eye = 0; eye < kEyes; ++eye) {
            views[eye].camera = eyeCamera(submission.camera, poses[eye], origin);
            views[eye].target = targetOf(commandBuffer, passes[eye], u32(images[eye].width), u32(images[eye].height));
        }

        stats = renderer.drawEyes(submission, views);
        [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> done) {
          gpuMicroseconds += u64((done.GPUEndTime - done.GPUStartTime) * 1e6);
          ++gpuFrames;
        }];
        report();
    }

    // The frame rate and the GPU's time every few seconds, in the log
    void report() {
        const auto now = std::chrono::steady_clock::now();
        if (reportFrames++ == 0) reportStart = now;
        const auto passed = now - reportStart;
        if (passed < kReportEvery) return;
        const u32 finished = std::max(gpuFrames.exchange(0), 1u);
        const u64 gpu = gpuMicroseconds.exchange(0);
        LOG_INFO("vr: %.1f frames a second, GPU %.1f ms a frame (both eyes)",
                 (reportFrames - 1) / std::chrono::duration<double>(passed).count(), double(gpu) / 1000.0 / finished);
        reportFrames = 0;
    }

    bool drawPreview(Render::Renderer& renderer, Render::FrameSubmission& submission, Render::FrameStats& stats) {
        return Platform::drawFrame(
            submission.width, submission.height,
            [&](const Platform::FrameTarget& target) {
                id<MTLCommandBuffer> commandBuffer = (__bridge id<MTLCommandBuffer>)target.commandBuffer.native;
                MTLRenderPassDescriptor* window = (__bridge MTLRenderPassDescriptor*)target.pass.native;
                const u32 eyeWidth = target.width / 2;
                for (id<MTLTexture> __strong& image : previewImages) {
                    if (image && image.width == eyeWidth && image.height == target.height) continue;
                    MTLTextureDescriptor* descriptor =
                        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                           width:eyeWidth
                                                                          height:target.height
                                                                       mipmapped:NO];
                    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
                    descriptor.storageMode = MTLStorageModePrivate;
                    image = [commandBuffer.device newTextureWithDescriptor:descriptor];
                }

                EyePose poses[kEyes];
                const f32 tanVertical = f32(target.height) / f32(eyeWidth);
                for (int eye = 0; eye < kEyes; ++eye) {
                    const bool left = eye == 0;
                    poses[eye].position = {left ? -kPreviewEyeOffset : kPreviewEyeOffset, 0, 0};
                    poses[eye].tanLeft = left ? -kPreviewTanOuter : -kPreviewTanInner;
                    poses[eye].tanRight = left ? kPreviewTanInner : kPreviewTanOuter;
                    poses[eye].tanUp = tanVertical;
                    poses[eye].tanDown = -tanVertical;
                }

                const std::string capture = std::move(submission.capturePath);
                submission.capturePath.clear();
                drawEyes(renderer, submission, poses, commandBuffer, previewImages, stats);
                id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
                for (int eye = 0; eye < kEyes; ++eye)
                    [blit copyFromTexture:previewImages[eye]
                              sourceSlice:0
                              sourceLevel:0
                             sourceOrigin:MTLOriginMake(0, 0, 0)
                               sourceSize:MTLSizeMake(eyeWidth, target.height, 1)
                                toTexture:window.colorAttachments[0].texture
                         destinationSlice:0
                         destinationLevel:0
                        destinationOrigin:MTLOriginMake(eye * eyeWidth, 0, 0)];
                [blit endEncoding];
                if (!capture.empty()) renderer.captureOutput(target, capture);
            },
            true);
    }

    bool drawHeadset(Render::Renderer& renderer, Render::FrameSubmission& submission, bool scene,
                     Render::FrameStats& stats) {
        if (!ready()) return false;

        XrFrameState frame{XR_TYPE_FRAME_STATE};
        if (!ok(xrWaitFrame(session, nullptr, &frame), "xrWaitFrame")) return false;
        if (!ok(xrBeginFrame(session, nullptr), "xrBeginFrame")) return false;

        XrCompositionLayerProjectionView layers[kEyes] = {{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},
                                                          {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
        const bool drawn =
            scene && frame.shouldRender && drawViews(renderer, submission, frame.predictedDisplayTime, layers, stats);

        XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        projection.space = space;
        projection.viewCount = kEyes;
        projection.views = layers;
        const XrCompositionLayerBaseHeader* shown[] = {
            reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection)};
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
        end.displayTime = frame.predictedDisplayTime;
        end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        end.layerCount = drawn ? 1 : 0;
        end.layers = drawn ? shown : nullptr;
        ok(xrEndFrame(session, &end), "xrEndFrame");
        return drawn;
    }

    bool drawViews(Render::Renderer& renderer, Render::FrameSubmission& submission, XrTime time,
                   XrCompositionLayerProjectionView (&layers)[kEyes], Render::FrameStats& stats) {
        XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
        locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        locate.displayTime = time;
        locate.space = space;
        XrViewState state{XR_TYPE_VIEW_STATE};
        XrView views[kEyes] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
        u32 count = 0;
        if (!ok(xrLocateViews(session, &locate, &state, kEyes, &count, views), "xrLocateViews")) return false;
        if (!(state.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT)) return false;

        id<MTLTexture> images[kEyes];
        int acquired = 0;
        bool waited = true;
        for (; acquired < kEyes; ++acquired) {
            u32 index = 0;
            if (!ok(xrAcquireSwapchainImage(eyes[acquired].swapchain, nullptr, &index), "xrAcquireSwapchainImage"))
                break;
            XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
            wait.timeout = XR_INFINITE_DURATION;
            waited = ok(xrWaitSwapchainImage(eyes[acquired].swapchain, &wait), "xrWaitSwapchainImage") && waited;
            images[acquired] = eyes[acquired].images[index];
        }

        const bool drawn = acquired == kEyes && waited;
        if (drawn) {
            EyePose poses[kEyes];
            for (int eye = 0; eye < kEyes; ++eye) {
                poses[eye] = poseOf(views[eye]);
                layers[eye].pose = views[eye].pose;
                layers[eye].fov = views[eye].fov;
                layers[eye].subImage.swapchain = eyes[eye].swapchain;
                layers[eye].subImage.imageRect = {{0, 0}, {i32(width), i32(height)}};
            }

            id<MTLCommandBuffer> commandBuffer = [Platform::windowQueue() commandBuffer];
            drawEyes(renderer, submission, poses, commandBuffer, images, stats);
            [commandBuffer commit];  // before the images go back: the runtime orders its reads after the work committed
        }

        for (int eye = 0; eye < acquired; ++eye)
            ok(xrReleaseSwapchainImage(eyes[eye].swapchain, nullptr), "xrReleaseSwapchainImage");
        return drawn;
    }
};

Headset::Headset(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Headset::~Headset() { stop(); }

std::unique_ptr<Headset> Headset::create() {
    const char* mode = Gear::switchGet("ZD_VR");
    if (!mode || !*mode || std::strcmp(mode, "0") == 0) return nullptr;
    auto impl = std::make_unique<Impl>();
    impl->preview = std::strcmp(mode, "preview") == 0;
    return std::unique_ptr<Headset>(new Headset(std::move(impl)));
}

bool Headset::draw(Render::Renderer& renderer, Render::FrameSubmission& submission, bool scene,
                   Render::FrameStats& stats) {
    @autoreleasepool {
        if (impl_->preview) return scene && impl_->drawPreview(renderer, submission, stats);
        return impl_->drawHeadset(renderer, submission, scene, stats);
    }
}

void Headset::stop() {
    // The last frame's completion handler writes the times: a command buffer after it on the queue waits it out
    if (id<MTLCommandQueue> queue = Platform::windowQueue()) {
        id<MTLCommandBuffer> last = [queue commandBuffer];
        [last commit];
        [last waitUntilCompleted];
    }

    if (!impl_->instance) return;
    if (impl_->running) xrRequestExitSession(impl_->session);
    impl_->destroySession();
    xrDestroyInstance(impl_->instance);
    impl_->instance = XR_NULL_HANDLE;
}

}  // namespace Host::VR
