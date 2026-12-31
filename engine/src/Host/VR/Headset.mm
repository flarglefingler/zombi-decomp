#include "VR/Headset.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <mutex>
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
#include "VR/Controllers.h"
#include "VR/EyeCamera.h"
#include "VR/EyeOverlay.h"
#include "VR/EyeResolution.h"
#include "VR/RecentreTwist.h"
#include "VR/RestingHeight.h"
#include "VR/Shove.h"
#include "VR/Swing.h"
#include "VR/Toss.h"

namespace Host::VR {
namespace {

constexpr int kEyes = 2;
constexpr f32 kPreviewEyeOffset = 0.032f;  // metres from the head's centre: half of a usual 64 mm
constexpr f32 kPreviewTanOuter = 1.1f;     // the preview's field of view, off-centre as a headset's is
constexpr f32 kPreviewTanInner = 0.9f;
constexpr f32 kPreviewLookYaw = 1.0f;      // radians to each side
constexpr f32 kPreviewLookPitch = 0.4f;
constexpr f64 kPreviewLookRate = 1.5;      // radians of the swing a second
constexpr f32 kPointerStill = 0.004f;  // of the panel
constexpr f32 kHeadJump = 0.25f;     // metres in a frame
constexpr f32 kHeadJumpTurn = 0.6f;  // radians in a frame
constexpr f32 kLongestFrame = 0.1f;  // seconds
constexpr u32 kHudWidth = 1600, kHudHeight = 900;  // the HUD's image, 16:9 as the game's 2D layers are
constexpr f32 kHudDistance = 2.0f;               // metres ahead of the eyes, which it goes with
constexpr f32 kHudPanelWidth = 2.3f;             // 60 degrees wide: the game's 91 would put its corners out of sight
constexpr f32 kScreenDistance = 2.5f;            // the screen of the menus and the videos, which stands still
constexpr f32 kScreenWidth = 3.2f;
constexpr f32 kLaserLength = 12.0f;               // in play; in a menu it ends on the panel
constexpr f32 kMenuLaserLength = 3.0f;           // beside the panel
constexpr u8 kTriggerClick = 128;                // the trigger as the mouse's button
constexpr f32 kSmallestScale = 0.25f;
constexpr i64 kFramesAhead = 2;                  // on the GPU at once: more only makes the picture later
constexpr i64 kLongestWait = 1'000'000'000;      // nanoseconds
constexpr auto kRetryAfter = std::chrono::seconds(3);  // between two looks for a headset
constexpr auto kReportEvery = std::chrono::seconds(5);

// Further than a head moves in a frame
bool recentred(const HeadOrigin& before, const HeadOrigin& now) {
    const Gear::Vec3 moved = now.position - before.position;
    return std::sqrt(Gear::dot(moved, moved)) > kHeadJump ||
           std::fabs(std::remainder(now.yaw - before.yaw, 2.0f * f32(M_PI))) > kHeadJumpTurn;
}

// 0 when the GPU's time decides
f32 fixedScale() {
    const char* text = Gear::switchGet("ZD_VR_SCALE");
    const f32 scale = text ? f32(std::atof(text)) : 0.0f;
    return scale > 0 ? std::clamp(scale, kSmallestScale, 1.0f) : 0.0f;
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

id<MTLTexture> plainImage(id<MTLDevice> device, u32 width, u32 height, bool mipmapped = false) {
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                          width:width
                                                                                         height:height
                                                                                      mipmapped:mipmapped];
    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    descriptor.storageMode = MTLStorageModePrivate;
    return [device newTextureWithDescriptor:descriptor];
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

// The preview's head turned to the left and right and up and down, as someone looking around a room does
void lookAround(EyePose& eye) {
    const f64 seconds = std::chrono::duration<f64>(std::chrono::steady_clock::now().time_since_epoch()).count();
    const f32 halfYaw = 0.5f * kPreviewLookYaw * f32(std::sin(seconds * kPreviewLookRate));
    const f32 halfPitch = 0.5f * kPreviewLookPitch * f32(std::sin(seconds * kPreviewLookRate * 1.7));
    eye.orientation[0] = std::cos(halfYaw) * std::sin(halfPitch);
    eye.orientation[1] = std::sin(halfYaw) * std::cos(halfPitch);
    eye.orientation[2] = -std::sin(halfYaw) * std::sin(halfPitch);
    eye.orientation[3] = std::cos(halfYaw) * std::cos(halfPitch);
}

// The first level of `from` into `to`
void copyImage(id<MTLCommandBuffer> commandBuffer, id<MTLTexture> from, id<MTLTexture> to) {
    id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
    [blit copyFromTexture:from
              sourceSlice:0
              sourceLevel:0
             sourceOrigin:MTLOriginMake(0, 0, 0)
               sourceSize:MTLSizeMake(from.width, from.height, 1)
                toTexture:to
         destinationSlice:0
         destinationLevel:0
        destinationOrigin:MTLOriginMake(0, 0, 0)];
    [blit endEncoding];
}

Pose headOf(const EyePose (&poses)[kEyes]) {
    Pose head = poses[0];
    head.position = (poses[0].position + poses[1].position) * 0.5f;
    return head;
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
    // A swapchain and its images
    struct Images {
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
    Images eyes[kEyes];
    u32 width = 0, height = 0;
    Pose stillPose;
    bool stillSet = false;  // placed where the head looked when it came
    std::unique_ptr<EyeOverlay> overlay;
    id<MTLTexture> hudImage;   // the 2D layers
    id<MTLTexture> handImage;  // the scanner's screen
    bool handImageDrawn = false;
    id<MTLTexture> flatImage;  // the window's frame, for the screen and the window
    HeadOrigin origin;
    bool originSet = false;
    RestingHeight restingHeight;
    HeadOrigin headLast;  // the head a frame ago, and when
    std::chrono::steady_clock::time_point headLastAt;
    ViewHeading drawnHeading;
    Controllers controllers;
    bool previewLooks = false;  // ZD_VR=look: the preview's head looks around

    // What the drawing thread read for the game's
    PadMap padMap;  // the game thread's
    std::atomic<bool> menu{false};  // the game is in a menu (steer)
    bool hadPlayer = false;  // the game thread's
    std::atomic<bool> recentre{
        false};  // asked for, or a player or the menu's camera came: ahead is where the head looks
    RecentreTwist recentreTwist;         // the game thread's
    std::mutex inputMutex;
    HeadLook head;
    ControllerState controls;
    HandPoses hands;
    struct HandView {
        bool valid = false;
        HandPoses hands;
        EyePose eyes[kEyes];
        HeadOrigin origin;
        ViewHeading heading;
    } handView;  // the hands as the last eyes saw them
    ::io::HandState handState;  // the game's, under inputMutex
    bool control = false;       // the player moves freely, the same
    struct Pointer {
        bool on = false;
        f32 x = 0, y = 0;            // 0 to 1 across the panel's image, y down
        u32 width = 0, height = 0;  // the image's
    } pointer;                       // where the right controller points in a menu
    f32 menuPointerX = 0, menuPointerY = 0;  // where the game last heard it move to (the game thread's)
    std::atomic<f32> aimError{0};  // the game thread's, for the report

    HeadAim aim;  // the game thread's
    Shove shove;  // the game thread's
    Swing swing;
    Toss toss;  // the game thread's
    id<MTLTexture> previewImages[kEyes];

    // The frame rate line
    std::chrono::steady_clock::time_point reportStart{};
    u32 reportFrames = 0;
    std::atomic<u32> gpuFrames{0};
    std::atomic<u64> gpuMicroseconds{0};

    EyeResolution resolution;
    const f32 scaleFixed = fixedScale();
    f32 scale = 1;                   // the 3D view's, in an eye's image
    std::atomic<f32> gpuLast{0};     // seconds, the last eyes'
    f32 period = 0;                  // seconds between two of the headset's frames
    dispatch_semaphore_t framesAhead = framesAheadMake();

    // Made empty and filled: it may be let go while a frame is still on the GPU
    static dispatch_semaphore_t framesAheadMake() {
        dispatch_semaphore_t made = dispatch_semaphore_create(0);
        for (i64 i = 0; i < kFramesAhead; ++i) dispatch_semaphore_signal(made);
        return made;
    }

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
        return controllers.create(instance);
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
        if (!ok(xrCreateReferenceSpace(session, &spaceInfo, &space), "xrCreateReferenceSpace") ||
            !controllers.attach(session) || !createImages()) {
            destroySession();
            return false;
        }

        return true;
    }

    bool makeImages(Images& made, u32 imageWidth, u32 imageHeight) {
        XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        info.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT | XR_SWAPCHAIN_USAGE_SAMPLED_BIT |
                          XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT | XR_SWAPCHAIN_USAGE_MUTABLE_FORMAT_BIT;
        info.format = MTLPixelFormatBGRA8Unorm_sRGB;
        info.sampleCount = info.faceCount = info.arraySize = info.mipCount = 1;
        info.width = imageWidth;
        info.height = imageHeight;
        if (!ok(xrCreateSwapchain(session, &info, &made.swapchain), "xrCreateSwapchain")) {
            made.swapchain = XR_NULL_HANDLE;
            return false;
        }

        u32 imageCount = 0;
        xrEnumerateSwapchainImages(made.swapchain, 0, &imageCount, nullptr);
        std::vector<XrSwapchainImageMetalKHR> images(imageCount, {XR_TYPE_SWAPCHAIN_IMAGE_METAL_KHR});
        if (!ok(xrEnumerateSwapchainImages(made.swapchain, imageCount, &imageCount,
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

            made.images.push_back(plain);
        }

        return true;
    }

    void dropImages(Images& made) {
        made.images.clear();
        if (made.swapchain) xrDestroySwapchain(made.swapchain);
        made.swapchain = XR_NULL_HANDLE;
    }

    // The image to draw into, null when the runtime gives none; `release` once the work that draws it is committed
    id<MTLTexture> acquire(Images& from) {
        u32 index = 0;
        if (!from.swapchain || !ok(xrAcquireSwapchainImage(from.swapchain, nullptr, &index), "xrAcquireSwapchainImage"))
            return nil;
        XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
        wait.timeout = XR_INFINITE_DURATION;
        ok(xrWaitSwapchainImage(from.swapchain, &wait), "xrWaitSwapchainImage");
        return from.images[index];
    }

    void release(Images& from) { ok(xrReleaseSwapchainImage(from.swapchain, nullptr), "xrReleaseSwapchainImage"); }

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

        width = views[0].recommendedImageRectWidth;
        height = views[0].recommendedImageRectHeight;

        for (Images& eye : eyes)
            if (!makeImages(eye, width, height)) return false;

        LOG_INFO("vr: %ux%u per eye", width, height);
        return true;
    }

    void destroySession() {
        for (Images& eye : eyes) dropImages(eye);
        controllers.detach();
        if (space) xrDestroySpace(space);
        if (session) xrDestroySession(session);
        space = XR_NULL_HANDLE;
        session = XR_NULL_HANDLE;
        running = originSet = stillSet = false;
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
                  ViewHeading heading, id<MTLCommandBuffer> commandBuffer, id<MTLTexture> const (&images)[kEyes],
                  const HandPoses& held, Render::FrameStats& stats) {
        // The runtime says nothing of a recentring (the Meta button held): the head is suddenly elsewhere
        const HeadOrigin headNow = headOriginOf(poses[0], poses[1]);
        const auto now = std::chrono::steady_clock::now();
        const f32 dt = std::chrono::duration<f32>(now - headLastAt).count();
        if (originSet && recentred(headLast, headNow)) {
            LOG_INFO("vr: the head jumped: recentred");
            originSet = stillSet = false;
        }

        if (recentre.exchange(false)) originSet = stillSet = false;
        headLast = headNow;
        headLastAt = now;
        if (!originSet) {
            origin = headNow;
            restingHeight.reset(headNow.position.y);
            originSet = true;
            const std::lock_guard<std::mutex> lock(inputMutex);
            ++head.origin;
        } else {
            turnAroundHead(origin, poses[0], poses[1], heading.yaw - drawnHeading.yaw);
            origin.position.y = restingHeight.update(headNow.position.y, std::min(dt, kLongestFrame));
        }

        drawnHeading = heading;
        publishHead(poses, held);

        MTLRenderPassDescriptor* const passes[kEyes] = {passInto(images[0]), passInto(images[1])};
        Render::EyeView views[kEyes];
        for (int eye = 0; eye < kEyes; ++eye) {
            views[eye].camera = eyeCamera(submission.camera, heading, poses[eye], origin);
            views[eye].target = targetOf(commandBuffer, passes[eye], u32(images[eye].width), u32(images[eye].height));
        }

        if (!hudImage) hudImage = plainImage(commandBuffer.device, kHudWidth, kHudHeight, true);
        if (!menu) stillSet = false;
        OverlayFrame over = overlayFrame(hudImage, headOf(poses), held, menu, [&](const Pose& pose) {
            return placeInGame(submission.camera.position, heading, pose, origin);
        });
        if (!handImage) handImage = plainImage(commandBuffer.device, kHudWidth, kHudHeight, true);
        bool screened = false;
        if (submission.displays)
            for (const Render::Display& display : *submission.displays) {
                if (!display.handScreen) continue;
                screened = true;
                over.screen = handImageDrawn ? handImage : nil;  // the frame before's
                over.screenRound = display.handScreen->round;
                over.screenPlace = display.handScreen->place;
                over.screenWidth = display.handScreen->width;
                over.screenHeight = display.handScreen->height;
            }

        handImageDrawn = screened;
        scaleUpdate();
        stats = renderer.drawEyes(submission, views, scale,
                                  targetOf(commandBuffer, passInto(hudImage), kHudWidth, kHudHeight),
                                  targetOf(commandBuffer, passInto(handImage), kHudWidth, kHudHeight),
                                  [&](int eye, const Gear::Mat4& viewProjection, void* depth) {
                                      // In a menu nothing of the level hides the hands
                                      drawOver(commandBuffer, images[eye], menu ? nil : (__bridge id<MTLTexture>)depth,
                                               viewProjection, views[eye].camera.position, over);
                                  });
        [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> done) {
          const f64 seconds = done.GPUEndTime - done.GPUStartTime;
          gpuMicroseconds += u64(seconds * 1e6);
          gpuLast = f32(seconds);
          ++gpuFrames;
        }];
        report();
    }

    void scaleUpdate() {
        if (!scaleFixed) resolution.update(gpuLast.exchange(0), period);
        const f32 now = scaleFixed ? scaleFixed : preview ? 1.0f : resolution.scale();
        if (now != scale) LOG_INFO("vr: the 3D view at %.0f%% of the eyes' size", now * 100);
        scale = now;
    }

    void drawOver(id<MTLCommandBuffer> commandBuffer, id<MTLTexture> image, id<MTLTexture> depth,
                  const Gear::Mat4& viewProjection, Gear::Vec3 eye, const OverlayFrame& frame) {
        if (!overlay) overlay = EyeOverlay::create(commandBuffer.device);
        if (overlay) overlay->draw(commandBuffer, image, depth, viewProjection, eye, frame);
    }

    // The panel (still in a menu, else ahead of the head), the controllers and the laser, set in the eyes' world by `place`;
    // and where the laser meets a menu
    template <class Place>
    OverlayFrame overlayFrame(id<MTLTexture> image, const Pose& headPose, const HandPoses& held, bool still,
                              const Place& place) {
        OverlayFrame frame;
        const f32 heightOverWidth = f32(image.height) / f32(image.width);
        frame.panel = image;
        frame.panelWidth = still ? kScreenWidth : kHudPanelWidth;
        frame.panelHeight = frame.panelWidth * heightOverWidth;
        if (still) {
            if (!stillSet) placeStill(headPose);
            frame.panelPlace = place(stillPose);
        } else {
            frame.panelPlace = place(headPose);
            for (int axis = 0; axis < 3; ++axis)
                frame.panelPlace.m[12 + axis] += frame.panelPlace.m[4 + axis] * kHudDistance;
        }

        ::io::HandState state;
        {
            const std::lock_guard<std::mutex> lock(inputMutex);
            if (control) state = handState;
            if (handState.use == ::io::HandUse::Scanning) state.use = handState.use;
        }

        for (int hand = 0; hand < HandPoses::kHandCount; ++hand) {
            if (!held.valid[hand]) continue;
            // The arms take their place, and a weapon or the scanner the right one's
            if (!still && (state.arms || (hand == HandPoses::kRight && state.use != ::io::HandUse::Free))) continue;
            Pose pose = held.aim[hand];
            pose.position = held.grip[hand].position;
            frame.controllers[hand] = {true, place(pose)};
        }

        Pointer found;
        if (held.valid[HandPoses::kRight] &&
            (still || state.use == ::io::HandUse::Free || state.use == ::io::HandUse::Pointing)) {
            Gear::Mat4 aimed = place(held.aim[HandPoses::kRight]);
            if (!still) aimed = aimed * state.aim;
            const Gear::Vec3 from{aimed.m[12], aimed.m[13], aimed.m[14]};
            const Gear::Vec3 along{aimed.m[4], aimed.m[5], aimed.m[6]};
            f32 length = still ? kMenuLaserLength : kLaserLength;
            if (still) {
                const Gear::Mat4 toPanel = frame.panelPlace.inverse() * aimed;
                const f32 distance = -toPanel.m[13] / toPanel.m[5];
                found.x = 0.5f + (toPanel.m[12] + toPanel.m[4] * distance) / frame.panelWidth;
                found.y = 0.5f - (toPanel.m[14] + toPanel.m[6] * distance) / frame.panelHeight;
                found.on =
                    toPanel.m[5] > 0 && distance > 0 && found.x >= 0 && found.x <= 1 && found.y >= 0 && found.y <= 1;
                found.width = u32(image.width);
                found.height = u32(image.height);
                if (found.on) length = distance;
            }

            frame.laser = still || !state.scope;  // the scope has its own mark
            frame.laserFrom = from;
            frame.laserTo = from + along * length;
        }

        const std::lock_guard<std::mutex> lock(inputMutex);
        pointer = found;
        return frame;
    }

    // The frame rate and the GPU's time every few seconds, in the log
    void report() {
        const auto now = std::chrono::steady_clock::now();
        if (reportFrames++ == 0) reportStart = now;
        const auto passed = now - reportStart;
        if (passed < kReportEvery) return;
        const u32 finished = std::max(gpuFrames.exchange(0), 1u);
        const u64 gpu = gpuMicroseconds.exchange(0);
        LOG_INFO("vr: %.1f frames a second, GPU %.1f ms a frame (both eyes), the aim within %.1f degrees of the head",
                 (reportFrames - 1) / std::chrono::duration<double>(passed).count(), double(gpu) / 1000.0 / finished,
                 double(aimError.exchange(0)) * 180.0 / M_PI);
        reportFrames = 0;
    }

    void publishHead(const EyePose (&poses)[kEyes], const HandPoses& held) {
        const std::lock_guard<std::mutex> lock(inputMutex);
        handView = {true, held, {poses[0], poses[1]}, origin, drawnHeading};
        head.valid = true;
        headAngles(poses[0], poses[1], origin, head.yaw, head.pitch);
    }

    void clearInput() {
        const std::lock_guard<std::mutex> lock(inputMutex);
        head.valid = false;
        controls = {};
        hands = {};
        handView = {};
        pointer = {};
    }

    bool drawPreview(Render::Renderer& renderer, Render::FrameSubmission& submission, ViewHeading heading,
                     Render::FrameStats& stats) {
        return Platform::drawFrame(
            submission.width, submission.height,
            [&](const Platform::FrameTarget& target) {
                id<MTLCommandBuffer> commandBuffer = (__bridge id<MTLCommandBuffer>)target.commandBuffer.native;
                MTLRenderPassDescriptor* window = (__bridge MTLRenderPassDescriptor*)target.pass.native;
                const u32 eyeWidth = target.width / 2;
                for (id<MTLTexture> __strong& image : previewImages) {
                    if (image && image.width == eyeWidth && image.height == target.height) continue;
                    image = plainImage(commandBuffer.device, eyeWidth, target.height);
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
                    if (previewLooks) lookAround(poses[eye]);
                }

                const std::string capture = std::move(submission.capturePath);
                submission.capturePath.clear();
                drawEyes(renderer, submission, poses, heading, commandBuffer, previewImages, previewHands(), stats);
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

    // The preview's hands: held out ahead, the right one a little turned
    static HandPoses previewHands() {
        HandPoses held;
        held.time = std::chrono::duration<f64>(std::chrono::steady_clock::now().time_since_epoch()).count();
        for (int hand = 0; hand < HandPoses::kHandCount; ++hand) {
            const f32 side = hand == HandPoses::kLeft ? -1.0f : 1.0f;
            held.valid[hand] = true;
            held.aim[hand].position = {side * 0.17f, -0.2f, -0.5f};
            held.aim[hand].orientation[1] = 0.12f * side;
            held.aim[hand].orientation[3] = std::sqrt(1.0f - 0.12f * 0.12f);
            held.grip[hand] = held.aim[hand];
            held.grip[hand].position.y -= 0.04f;
            held.grip[hand].orientation[0] = 0.5f;  // the fist's axis 60 degrees up
            held.grip[hand].orientation[1] = held.grip[hand].orientation[2] = 0;
            held.grip[hand].orientation[3] = 0.866f;
        }

        return held;
    }

    bool drawHeadset(Render::Renderer& renderer, Render::FrameSubmission& submission, bool scene, ViewHeading heading,
                     Render::FrameStats& stats) {
        if (!ready()) {
            clearInput();
            return false;
        }

        // Until a frame before is off the GPU: the head is read as late as it can be
        dispatch_semaphore_wait(framesAhead, dispatch_time(DISPATCH_TIME_NOW, kLongestWait));
        dispatch_semaphore_signal(framesAhead);

        XrFrameState frame{XR_TYPE_FRAME_STATE};
        if (!ok(xrWaitFrame(session, nullptr, &frame), "xrWaitFrame")) return false;
        if (!ok(xrBeginFrame(session, nullptr), "xrBeginFrame")) return false;

        period = f32(f64(frame.predictedDisplayPeriod) * 1e-9);
        const ControllerState read = controllers.read(session);
        {
            const std::lock_guard<std::mutex> lock(inputMutex);
            if (read.pad.connected != controls.pad.connected)
                LOG_INFO("vr: controllers %s", read.pad.connected ? "on" : "off");
            controls = read;
            hands = controllers.poses(space, frame.predictedDisplayTime);
        }

        XrCompositionLayerProjectionView layers[kEyes] = {{XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW},
                                                          {XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW}};
        XrView views[kEyes] = {{XR_TYPE_VIEW}, {XR_TYPE_VIEW}};
        const bool seen = locateViews(frame.predictedDisplayTime, views) && frame.shouldRender;
        const bool drawn = seen && (scene ? drawViews(renderer, submission, views, heading, layers, stats)
                                          : drawScreen(renderer, submission, views, layers, stats));

        XrCompositionLayerProjection projection{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
        projection.space = space;
        projection.viewCount = kEyes;
        projection.views = layers;
        const auto* layer = reinterpret_cast<const XrCompositionLayerBaseHeader*>(&projection);
        XrFrameEndInfo end{XR_TYPE_FRAME_END_INFO};
        end.displayTime = frame.predictedDisplayTime;
        end.environmentBlendMode = XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
        end.layerCount = drawn ? 1 : 0;
        end.layers = drawn ? &layer : nullptr;
        ok(xrEndFrame(session, &end), "xrEndFrame");
        return drawn;
    }

    bool locateViews(XrTime time, XrView (&views)[kEyes]) {
        XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
        locate.viewConfigurationType = XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
        locate.displayTime = time;
        locate.space = space;
        XrViewState state{XR_TYPE_VIEW_STATE};
        u32 count = 0;
        return ok(xrLocateViews(session, &locate, &state, kEyes, &count, views), "xrLocateViews") &&
               (state.viewStateFlags & XR_VIEW_STATE_ORIENTATION_VALID_BIT);
    }

    void commitCounted(id<MTLCommandBuffer> commandBuffer) {
        dispatch_semaphore_t counted = framesAhead;
        const bool taken = dispatch_semaphore_wait(counted, DISPATCH_TIME_NOW) == 0;
        if (taken) [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer>) { dispatch_semaphore_signal(counted); }];
        [commandBuffer commit];
    }

    bool acquireEyes(id<MTLTexture> __strong (&images)[kEyes]) {
        images[0] = acquire(eyes[0]);
        images[1] = acquire(eyes[1]);
        if (images[0] && images[1]) return true;
        if (images[0]) release(eyes[0]);
        if (images[1]) release(eyes[1]);
        return false;
    }

    void releaseEyes() {
        release(eyes[0]);
        release(eyes[1]);
    }

    void projectionOf(const XrView (&views)[kEyes], XrCompositionLayerProjectionView (&layers)[kEyes]) {
        for (int eye = 0; eye < kEyes; ++eye) {
            layers[eye].pose = views[eye].pose;
            layers[eye].fov = views[eye].fov;
            layers[eye].subImage.swapchain = eyes[eye].swapchain;
            layers[eye].subImage.imageRect = {{0, 0}, {i32(width), i32(height)}};
        }
    }

    // A menu's panel or the screen stays where the head looked when it came
    void placeStill(const Pose& headPose) {
        const EyePose looking{headPose};
        const f32 yaw = headOriginOf(looking, looking).yaw;
        stillPose = {};
        stillPose.orientation[1] = std::sin(yaw * 0.5f);
        stillPose.orientation[3] = std::cos(yaw * 0.5f);
        stillPose.position = headPose.position - Gear::Vec3{std::sin(yaw), 0, std::cos(yaw)} * kScreenDistance;
        stillSet = true;
    }

    bool drawViews(Render::Renderer& renderer, Render::FrameSubmission& submission, const XrView (&views)[kEyes],
                   ViewHeading heading, XrCompositionLayerProjectionView (&layers)[kEyes], Render::FrameStats& stats) {
        id<MTLTexture> images[kEyes];
        if (!acquireEyes(images)) return false;
        const EyePose poses[kEyes] = {poseOf(views[0]), poseOf(views[1])};
        projectionOf(views, layers);
        id<MTLCommandBuffer> commandBuffer = [Platform::windowQueue() commandBuffer];
        drawEyes(renderer, submission, poses, heading, commandBuffer, images, hands, stats);
        // Before the images go back: the runtime orders its reads after the work committed
        commitCounted(commandBuffer);
        releaseEyes();
        return true;
    }

    // The frames without a 3D view (the menus, the loading, the videos): the window's picture on a screen in the dark, and
    // in the window
    bool drawScreen(Render::Renderer& renderer, Render::FrameSubmission& submission, const XrView (&views)[kEyes],
                    XrCompositionLayerProjectionView (&layers)[kEyes], Render::FrameStats& stats) {
        const u32 frameWidth = submission.width, frameHeight = submission.height;
        id<MTLTexture> images[kEyes];
        if (!frameWidth || !frameHeight || !acquireEyes(images)) return false;
        if (!flatImage || flatImage.width != frameWidth || flatImage.height != frameHeight)
            flatImage = plainImage(Platform::windowQueue().device, frameWidth, frameHeight, true);

        id<MTLCommandBuffer> commandBuffer = [Platform::windowQueue() commandBuffer];
        stats = renderer.draw(submission, targetOf(commandBuffer, passInto(flatImage), frameWidth, frameHeight));
        id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
        [blit generateMipmapsForTexture:flatImage];
        [blit endEncoding];

        // The headset's own space stands for the game's world
        constexpr f32 kNear = 0.05f, kFar = 50.0f;
        const EyePose poses[kEyes] = {poseOf(views[0]), poseOf(views[1])};
        const HeadOrigin still{};
        const OverlayFrame over = overlayFrame(flatImage, headOf(poses), hands, true,
                                               [&](const Pose& pose) { return placeInGame({}, {}, pose, still); });
        for (int eye = 0; eye < kEyes; ++eye) {
            MTLRenderPassDescriptor* dark = passInto(images[eye]);
            dark.colorAttachments[0].loadAction = MTLLoadActionClear;
            dark.colorAttachments[0].clearColor = MTLClearColorMake(0, 0, 0, 1);
            [[commandBuffer renderCommandEncoderWithDescriptor:dark] endEncoding];
            const Render::Camera camera = eyeCamera({}, {}, poses[eye], still);
            drawOver(commandBuffer, images[eye], nil, camera.projection(camera.aspect, kNear, kFar) * camera.view(),
                     camera.position, over);
        }

        commitCounted(commandBuffer);
        resolution.restart();
        releaseEyes();
        Platform::drawFrame(
            frameWidth, frameHeight,
            [&](const Platform::FrameTarget& target) {
                MTLRenderPassDescriptor* pass = (__bridge MTLRenderPassDescriptor*)target.pass.native;
                copyImage((__bridge id<MTLCommandBuffer>)target.commandBuffer.native, flatImage,
                          pass.colorAttachments[0].texture);
            },
            true);
        projectionOf(views, layers);
        return true;
    }
};

Headset::Headset(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Headset::~Headset() { stop(); }

std::unique_ptr<Headset> Headset::create() {
    const char* mode = Gear::switchGet("ZD_VR");
    if (!mode || !*mode || std::strcmp(mode, "0") == 0) return nullptr;
    auto impl = std::make_unique<Impl>();
    impl->previewLooks = std::strcmp(mode, "look") == 0;
    impl->preview = impl->previewLooks || std::strcmp(mode, "preview") == 0;
    return std::unique_ptr<Headset>(new Headset(std::move(impl)));
}

void Headset::steer(LyN::Input::Input& input, const GameLook& game, f32 dt) {
    HeadLook head;
    ControllerState controls;
    Impl::Pointer pointer;
    Impl::HandView hand;
    {
        const std::lock_guard<std::mutex> lock(impl_->inputMutex);
        pointer = impl_->pointer;
        hand = impl_->handView;
        head = impl_->head;
        controls = impl_->controls;
        impl_->handState = game.hands;
        impl_->control = game.looks;
    }

    impl_->menu = game.menu;
    if (game.player != impl_->hadPlayer) impl_->recentre = true;
    impl_->hadPlayer = game.player;
    // The headset is the game's display: it does not pause when the Mac's window is not the active one
    input.windowActive = true;
    const Pose headPose = headOf(hand.eyes);
    if (hand.valid && impl_->recentreTwist.update(hand.hands, headPose, dt)) {
        LOG_INFO("vr: both hands twisted: recentred");
        impl_->recentre = true;
    }

    if (controls.pad.connected) input.pads[0] = impl_->padMap.pad(controls, game.menu);

    // In a menu the right controller is the mouse: its trigger clicks where it points
    if (game.menu && pointer.on) {
        LyN::Input::pointerInWindow(pointer.x * f32(pointer.width), pointer.y * f32(pointer.height), i32(pointer.width),
                                    i32(pointer.height), input.pointerX, input.pointerY);
        if (controls.pad.rightTrigger > kTriggerClick) input.mouseButtons |= 1;
        input.pads[0].rightTrigger = 0;

        // The menus' rows answer a mouse that moves: not the hand's shake, or the stick could not choose
        const f32 movedX = pointer.x - impl_->menuPointerX, movedY = pointer.y - impl_->menuPointerY;
        if (std::fabs(movedX) > kPointerStill || std::fabs(movedY) > kPointerStill) {
            input.mouseX += movedX * f32(pointer.width);
            input.mouseY += movedY * f32(pointer.height);
            impl_->menuPointerX = pointer.x;
            impl_->menuPointerY = pointer.y;
        }
    }

    const f32 turnStick =
        !game.menu && std::fabs(controls.rightX) > std::fabs(controls.rightY) ? controls.rightX : 0.0f;
    const MouseMove move = impl_->aim.update(head, game, turnStick, dt);
    input.mouseX += move.x;
    input.mouseY += move.y;
    // The hands for the gamecode, turned with the view as the next eyes will be
    input.hands = {};
    input.hands.eyes = true;
    input.hands.control = game.looks;
    // Two hands swinging or aiming one thing go ahead together too
    const bool shoved = impl_->shove.update(hand.hands, headPose, dt) && !game.hands.both;
    impl_->swing.update(hand.hands, headPose);
    const bool tossed = impl_->toss.update(hand.hands, headPose);
    if (hand.valid && !game.cinematic && hand.hands.valid[HandPoses::kRight]) {
        const ViewHeading heading = impl_->aim.heading();
        turnAroundHead(hand.origin, hand.eyes[0], hand.eyes[1], heading.yaw - hand.heading.yaw);
        const auto place = [&](const Pose& pose) { return placeInGame({}, heading, pose, hand.origin); };
        input.hands.tracked = true;
        input.hands.aim = place(hand.hands.aim[HandPoses::kRight]);
        input.hands.grip = place(hand.hands.grip[HandPoses::kRight]);
        input.hands.leftTracked = hand.hands.valid[HandPoses::kLeft];
        input.hands.leftGrip = place(hand.hands.grip[HandPoses::kLeft]);
        input.hands.leftHolds = controls.leftGrip;
        input.hands.head = place(headPose);
        input.hands.shove = shoved && !game.menu;
        input.hands.swing = impl_->swing.speed();
        input.hands.swingAge = impl_->swing.age();
        if (tossed) {
            Pose from = hand.hands.grip[HandPoses::kRight], to = from;
            to.position = from.position + impl_->toss.velocity();
            const Gear::Mat4 a = place(from), b = place(to);
            input.hands.toss = {b.m[12] - a.m[12], b.m[13] - a.m[13], b.m[14] - a.m[14]};
        }
    }

    impl_->aimError = std::max(impl_->aimError.load(), impl_->aim.largestErrorTake());
}

ViewHeading Headset::heading() const { return impl_->aim.heading(); }

bool Headset::draw(Render::Renderer& renderer, Render::FrameSubmission& submission, bool scene, ViewHeading heading,
                   Render::FrameStats& stats) {
    @autoreleasepool {
        if (impl_->preview) return scene && impl_->drawPreview(renderer, submission, heading, stats);
        return impl_->drawHeadset(renderer, submission, scene, heading, stats);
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
