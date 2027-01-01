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
#include <utility>
#include <vector>

#include <openxr/openxr.h>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Platform/Platform.h"
#include "Render/EyeView.h"
#include "VR/Controllers.h"
#include "VR/EyeCamera.h"
#include "VR/EyeOverlay.h"
#include "VR/EyeResolution.h"
#include "VR/HeadsetGraphics.h"
#include "VR/RecentreTwist.h"
#include "VR/RestingHeight.h"
#include "VR/Shove.h"
#include "VR/SpeedCheck.h"
#include "VR/Swing.h"
#include "VR/Toss.h"

namespace Host::VR {
namespace {

constexpr int kEyes = 2;
// A pose read for one frame's eyes is in the game's next update, whose picture is drawn in the frame after that one
constexpr f32 kFramesToEyes = 2;
constexpr f32 kLongestToEyes = 0.05f;  // seconds, whatever the runtime calls a frame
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
// The HUD's ammunition and torch gauges (mc_ammo, mc_battery) in it: their corner and their size; how wide they are by the
// hand, and where from its grip in the head's axes, in metres
constexpr f32 kGauges[4] = {1000 / 1280.0f, 5 / 720.0f, 280 / 1280.0f, 125 / 720.0f};
constexpr f32 kGaugesWidth = 0.19f;
constexpr Gear::Vec3 kGaugesFromHand{0.115f, 0.06f, 0.0f};
constexpr f32 kScreenDistance = 2.5f;  // the screen of the menus and the videos, which stands still
constexpr f32 kScreenWidth = 3.2f;
constexpr f32 kLaserLength = 12.0f;  // in play; in a menu it ends on the panel
constexpr f32 kMenuLaserLength = 3.0f;  // beside the panel
constexpr u8 kTriggerClick = 128;  // the trigger as the mouse's button
constexpr f32 kSmallestScale = 0.25f;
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

// The runtime registered for the user (OXRSys Home writes ~/.config/openxr/1/active_runtime.json), which the loader does not
// find on macOS by itself; XR_RUNTIME_JSON names another
void nameRuntime() {
#ifdef __APPLE__
    if (std::getenv("XR_RUNTIME_JSON")) return;
    const char* home = std::getenv("HOME");
    if (!home) return;
    std::error_code error;
    const std::filesystem::path manifest =
        std::filesystem::canonical(std::filesystem::path(home) / ".config/openxr/1/active_runtime.json", error);
    if (!error) setenv("XR_RUNTIME_JSON", manifest.c_str(), 0);
#endif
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

bool succeeded(XrInstance instance, XrResult result, const char* what) {
    if (XR_SUCCEEDED(result)) return true;
    char name[XR_MAX_RESULT_STRING_SIZE] = "";
    if (instance) xrResultToString(instance, result, name);
    LOG_ERROR("vr: %s failed: %s (%d)", what, name, int(result));
    return false;
}

XrInstance makeInstance() {
    nameRuntime();
    const char* extensions[] = {HeadsetGraphics::extension()};
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
    std::strncpy(info.applicationInfo.applicationName, "ZOMBI", XR_MAX_APPLICATION_NAME_SIZE - 1);
    info.applicationInfo.apiVersion = XR_API_VERSION_1_0;
    info.enabledExtensionCount = 1;
    info.enabledExtensionNames = extensions;
    XrInstance instance = XR_NULL_HANDLE;
    if (!succeeded(XR_NULL_HANDLE, xrCreateInstance(&info, &instance), "xrCreateInstance (is a runtime registered?)"))
        return XR_NULL_HANDLE;

    XrInstanceProperties properties{XR_TYPE_INSTANCE_PROPERTIES};
    xrGetInstanceProperties(instance, &properties);
    LOG_INFO("vr: runtime %s", properties.runtimeName);
    return instance;
}

XrResult findSystem(XrInstance instance, XrSystemId& system) {
    XrSystemGetInfo info{XR_TYPE_SYSTEM_GET_INFO};
    info.formFactor = XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    return xrGetSystem(instance, &info, &system);
}

const char* modeAsked() {
    const char* mode = Gear::switchGet("ZD_VR");
    return !mode || !*mode || std::strcmp(mode, "0") == 0 ? nullptr : mode;
}

bool previewAsked(const char* mode) { return std::strcmp(mode, "look") == 0 || std::strcmp(mode, "preview") == 0; }

// Headset::prepare's, until the headset takes it
struct Prepared {
    XrInstance instance = XR_NULL_HANDLE;
    bool failed = false;  // the renderer's device was made without the runtime's word
} prepared;

}  // namespace

struct Headset::Impl {
    // A swapchain and its images
    struct Images {
        XrSwapchain swapchain = XR_NULL_HANDLE;
        std::vector<EyeImage> images;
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
    HeadsetGraphics graphics;
    EyeImage hudImage;  // the 2D layers
    EyeImage handImage;  // the scanner's screen
    bool handImageDrawn = false;
    EyeImage flatImage;  // the window's frame, for the screen and the window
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
    RecentreTwist recentreTwist;  // the game thread's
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
        f32 period = 0;  // seconds between two frames of the headset
    } handView;  // the hands as the last eyes saw them
    ::io::HandState handState;  // the game's, under inputMutex
    bool control = false;  // the player moves freely, the same
    struct Pointer {
        bool on = false;
        f32 x = 0, y = 0;  // 0 to 1 across the panel's image, y down
        u32 width = 0, height = 0;  // the image's
    } pointer;  // where the right controller points in a menu
    f32 menuPointerX = 0, menuPointerY = 0;  // where the game last heard it move to (the game thread's)
    f32 fingerX = 0, fingerY = 0;  // and the finger on the pad, the same
    std::atomic<f32> aimError{0};  // the game thread's, for the report

    HeadAim aim;  // the game thread's
    Shove shove;  // the game thread's
    SpeedCheck speedCheck;  // the game thread's, as the gestures
    Swing swing;
    Toss toss;  // the game thread's
    EyeImage previewImages[kEyes];

    // The frame rate line
    std::chrono::steady_clock::time_point reportStart{};
    u32 reportFrames = 0;
    GpuTimes gpuTimes;  // since the last line

    EyeResolution resolution;
    const f32 scaleFixed = fixedScale();
    f32 scale = 1;  // the 3D view's, in an eye's image
    f32 period = 0;  // seconds between two of the headset's frames

    bool ok(XrResult result, const char* what) { return succeeded(instance, result, what); }

    // The session, its space and the eyes' images. False when there is no headset yet
    bool createSession() {
        const XrResult found = findSystem(instance, system);
        if (found == XR_ERROR_FORM_FACTOR_UNAVAILABLE) return false;
        if (!ok(found, "xrGetSystem") || !graphics.ready()) return false;
        if (!ok(graphics.createSession(instance, system, session), "xrCreateSession")) {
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

    bool makeImages(Images& made, i64 format, u32 imageWidth, u32 imageHeight) {
        XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        info.usageFlags = HeadsetGraphics::swapchainUsage();
        info.format = format;
        info.sampleCount = info.faceCount = info.arraySize = info.mipCount = 1;
        info.width = imageWidth;
        info.height = imageHeight;
        if (!ok(xrCreateSwapchain(session, &info, &made.swapchain), "xrCreateSwapchain")) {
            made.swapchain = XR_NULL_HANDLE;
            return false;
        }

        return graphics.swapchainImages(made.swapchain, imageWidth, imageHeight, made.images);
    }

    void dropImages(Images& made) {
        for (EyeImage& image : made.images) graphics.drop(image);
        made.images.clear();
        if (made.swapchain) xrDestroySwapchain(made.swapchain);
        made.swapchain = XR_NULL_HANDLE;
    }

    // The image to draw into, null when the runtime gives none; `release` once the work that draws it is committed
    EyeImage acquire(Images& from) {
        u32 index = 0;
        if (!from.swapchain || !ok(xrAcquireSwapchainImage(from.swapchain, nullptr, &index), "xrAcquireSwapchainImage"))
            return {};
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
        i64 format = 0;
        if (!graphics.chooseFormat({formats.begin(), formats.end()}, format)) {
            LOG_ERROR("vr: the runtime has no 8-bit sRGB images");
            return false;
        }

        width = views[0].recommendedImageRectWidth;
        height = views[0].recommendedImageRectHeight;

        for (Images& eye : eyes)
            if (!makeImages(eye, format, width, height)) return false;

        LOG_INFO("vr: %ux%u per eye", width, height);
        return true;
    }

    void destroySession() {
        graphics.waitIdle();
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
        if (!instance) {
            instance = std::exchange(prepared.instance, XR_NULL_HANDLE);
            if (!instance && !prepared.failed) instance = makeInstance();
            if (!instance || !controllers.create(instance)) {
                givenUp = true;
                return false;
            }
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
                  ViewHeading heading, Render::CommandBufferHandle commands, const EyeImage (&images)[kEyes],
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

        Render::EyeView views[kEyes];
        for (int eye = 0; eye < kEyes; ++eye) {
            views[eye].camera = eyeCamera(submission.camera, heading, poses[eye], origin);
            views[eye].target = graphics.target(commands, images[eye]);
        }

        if (!hudImage) hudImage = graphics.makeImage(kHudWidth, kHudHeight, true);
        if (!menu) stillSet = false;
        OverlayFrame over = overlayFrame(hudImage, headOf(poses), held, menu, [&](const Pose& pose) {
            return placeInGame(submission.camera.position, heading, pose, origin);
        });
        if (!handImage) handImage = graphics.makeImage(kHudWidth, kHudHeight, true);
        bool screened = false;
        if (submission.displays)
            for (const Render::Display& display : *submission.displays) {
                if (!display.handScreen) continue;
                screened = true;
                over.screen = handImageDrawn ? handImage.texture : Render::TextureHandle{};  // the frame before's
                over.screenRound = display.handScreen->round;
                over.screenPlace = display.handScreen->place;
                over.screenWidth = display.handScreen->width;
                over.screenHeight = display.handScreen->height;
            }

        handImageDrawn = screened;
        scaleUpdate();
        stats = renderer.drawEyes(submission, views, scale, graphics.target(commands, hudImage),
                                  graphics.target(commands, handImage),
                                  [&](int eye, const Gear::Mat4& viewProjection, void* depth) {
                                      // In a menu nothing of the level hides the hands
                                      graphics.overlay(commands, images[eye], menu ? nullptr : depth, viewProjection,
                                                       views[eye].camera.position, over);
                                  });
        graphics.measure(commands);
        report();
    }

    void scaleUpdate() {
        const GpuTimes times = graphics.takeTimes();
        gpuTimes.frames += times.frames;
        gpuTimes.seconds += times.seconds;
        if (!scaleFixed) resolution.update(times.last, period);
        const f32 now = scaleFixed ? scaleFixed : preview ? 1.0f : resolution.scale();
        if (now != scale) LOG_INFO("vr: the 3D view at %.0f%% of the eyes' size", now * 100);
        scale = now;
    }

    // The panel (still in a menu, else ahead of the head), the controllers and the laser, set in the eyes' world by `place`;
    // and where the laser meets a menu
    template <class Place>
    OverlayFrame overlayFrame(const EyeImage& image, const Pose& headPose, const HandPoses& held, bool still,
                              const Place& place) {
        OverlayFrame frame;
        const f32 heightOverWidth = f32(image.height) / f32(image.width);
        frame.panel = image.texture;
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

        // The ammunition's and the torch's gauges, out of the panel, over the hand that has the weapon and toward the head
        if (!still && state.arms) {
            std::ranges::copy(kGauges, frame.part);
            frame.partShown = held.valid[HandPoses::kRight] && !state.points && !state.padMenu &&
                              state.use != ::io::HandUse::Scanning;
            frame.partWidth = kGaugesWidth;
            frame.partHeight = kGaugesWidth * heightOverWidth * kGauges[3] / kGauges[2];
            Pose pose = headPose;
            pose.position = held.grip[HandPoses::kRight].position + turned(headPose, kGaugesFromHand);
            frame.partPlace = place(pose);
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

            frame.laser = still || !(state.scope || state.points || state.padMenu);  // the scope has its own mark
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
        const f64 gpu = gpuTimes.seconds * 1000.0 / std::max(gpuTimes.frames, 1u);
        gpuTimes = {};
        LOG_INFO("vr: %.1f frames a second, GPU %.1f ms a frame (both eyes), the aim within %.1f degrees of the head",
                 (reportFrames - 1) / std::chrono::duration<double>(passed).count(), gpu,
                 double(aimError.exchange(0)) * 180.0 / M_PI);
        reportFrames = 0;
    }

    void publishHead(const EyePose (&poses)[kEyes], const HandPoses& held) {
        const std::lock_guard<std::mutex> lock(inputMutex);
        handView = {true, held, {poses[0], poses[1]}, origin, drawnHeading, period};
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
                const u32 eyeWidth = target.width / 2;
                for (EyeImage& image : previewImages) {
                    if (image && image.width == eyeWidth && image.height == target.height) continue;
                    graphics.drop(image);
                    image = graphics.makeImage(eyeWidth, target.height);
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
                drawEyes(renderer, submission, poses, heading, target.commandBuffer, previewImages, previewHands(),
                         stats);
                for (int eye = 0; eye < kEyes; ++eye)
                    graphics.copy(target.commandBuffer, previewImages[eye], target, eye * eyeWidth);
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
        graphics.waitForRoom();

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

    bool acquireEyes(EyeImage (&images)[kEyes]) {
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
        EyeImage images[kEyes];
        if (!acquireEyes(images)) return false;
        const EyePose poses[kEyes] = {poseOf(views[0]), poseOf(views[1])};
        projectionOf(views, layers);
        const Render::CommandBufferHandle commands = graphics.begin();
        drawEyes(renderer, submission, poses, heading, commands, images, hands, stats);
        // Before the images go back: the runtime orders its reads after the work committed
        graphics.commit(commands, {images[0], images[1]});
        releaseEyes();
        return true;
    }

    // The frames without a 3D view (the menus, the loading, the videos): the window's picture on a screen in the dark, and
    // in the window
    bool drawScreen(Render::Renderer& renderer, Render::FrameSubmission& submission, const XrView (&views)[kEyes],
                    XrCompositionLayerProjectionView (&layers)[kEyes], Render::FrameStats& stats) {
        const u32 frameWidth = submission.width, frameHeight = submission.height;
        EyeImage images[kEyes];
        if (!frameWidth || !frameHeight || !acquireEyes(images)) return false;
        if (!flatImage || flatImage.width != frameWidth || flatImage.height != frameHeight) {
            graphics.drop(flatImage);
            flatImage = graphics.makeImage(frameWidth, frameHeight, true);
        }

        const Render::CommandBufferHandle commands = graphics.begin();
        stats = renderer.draw(submission, graphics.target(commands, flatImage));
        graphics.makeMipmaps(commands, flatImage);

        // The headset's own space stands for the game's world
        constexpr f32 kNear = 0.05f, kFar = 50.0f;
        const EyePose poses[kEyes] = {poseOf(views[0]), poseOf(views[1])};
        const HeadOrigin still{};
        const OverlayFrame over = overlayFrame(flatImage, headOf(poses), hands, true,
                                               [&](const Pose& pose) { return placeInGame({}, {}, pose, still); });
        for (int eye = 0; eye < kEyes; ++eye) {
            graphics.clear(commands, images[eye]);
            const Render::Camera camera = eyeCamera({}, {}, poses[eye], still);
            graphics.overlay(commands, images[eye], nullptr,
                             camera.projection(camera.aspect, kNear, kFar) * camera.view(), camera.position, over);
        }

        graphics.commit(commands, {images[0], images[1]});
        resolution.restart();
        releaseEyes();
        Platform::drawFrame(
            frameWidth, frameHeight,
            [&](const Platform::FrameTarget& target) { graphics.copy(target.commandBuffer, flatImage, target, 0); },
            true);
        projectionOf(views, layers);
        return true;
    }
};

Headset::Headset(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
Headset::~Headset() { stop(); }

void Headset::prepare() {
#ifdef ZD_USE_VULKAN
    const char* mode = modeAsked();
    if (!mode || previewAsked(mode)) return;
    XrSystemId system = XR_NULL_SYSTEM_ID;
    prepared.instance = makeInstance();
    prepared.failed = !prepared.instance ||
                      !succeeded(prepared.instance, findSystem(prepared.instance, system),
                                 "xrGetSystem (is the headset connected? it has to be before the game starts)") ||
                      !HeadsetGraphics::prepare(prepared.instance, system);
    if (prepared.failed && prepared.instance) xrDestroyInstance(std::exchange(prepared.instance, XR_NULL_HANDLE));
#endif
}

std::unique_ptr<Headset> Headset::create() {
    const char* mode = modeAsked();
    if (!mode) return nullptr;
    auto impl = std::make_unique<Impl>();
    impl->preview = previewAsked(mode);
    impl->previewLooks = std::strcmp(mode, "look") == 0;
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
        impl_->control = game.looks || game.hands.padMenu;
    }

    impl_->menu = game.menu;
    if (game.player != impl_->hadPlayer) impl_->recentre = true;
    impl_->hadPlayer = game.player;
    // The headset is the game's display: it does not pause when the Mac's window is not the active one
    input.windowActive = true;
    if (hand.valid) impl_->speedCheck.update(hand.hands);
    const Pose headPose = headOf(hand.eyes);
    if (hand.valid && impl_->recentreTwist.update(hand.hands, headPose, dt)) {
        LOG_INFO("vr: both hands twisted: recentred");
        impl_->recentre = true;
    }

    if (controls.pad.connected)
        input.pads[0] = impl_->padMap.pad(controls, game.menu || game.hands.padMenu, game.hands.padEdge);

    // The pad's screen in the left hand is a touch screen: the finger on it is the mouse with its button down
    if (game.hands.padMenu) {
        input.pads[0].rightTrigger = 0;
        if (game.hands.points) {
            constexpr f32 kWidth = 1280, kHeight = 720;  // any window's of the movies' shape
            input.pointerX = game.hands.touchX;
            input.pointerY = game.hands.touchY;
            input.mouseX += (game.hands.touchX - impl_->fingerX) * kWidth;
            input.mouseY += (game.hands.touchY - impl_->fingerY) * kHeight;
            impl_->fingerX = game.hands.touchX;
            impl_->fingerY = game.hands.touchY;
        }

        if (game.hands.touches) input.mouseButtons |= 1;
    }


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

    const f32 turnStick = !game.menu && !game.hands.padMenu && std::fabs(controls.rightX) > std::fabs(controls.rightY)
                              ? controls.rightX
                              : 0.0f;
    const MouseMove move = impl_->aim.update(head, game, turnStick, dt);
    input.mouseX += move.x;
    input.mouseY += move.y;
    // The hands for the gamecode, turned with the view as the next eyes will be
    input.hands = {};
    input.hands.eyes = true;
    input.hands.control = game.looks || game.hands.padMenu;
    // Two hands swinging or aiming one thing go ahead together too, and one with the pad shoves nothing
    const bool shoved =
        impl_->shove.update(hand.hands, headPose, dt) && !game.hands.both && game.hands.pad != ::io::HandPad::Held;
    impl_->swing.update(hand.hands, headPose);
    const bool tossed = impl_->toss.update(hand.hands, headPose);
    if (hand.valid && !game.cinematic && hand.hands.valid[HandPoses::kRight]) {
        const ViewHeading heading = impl_->aim.heading();
        turnAroundHead(hand.origin, hand.eyes[0], hand.eyes[1], heading.yaw - hand.heading.yaw);
        const auto place = [&](const Pose& pose) { return placeInGame({}, heading, pose, hand.origin); };
        // What the game puts in them is seen some frames after they were read
        const HandPoses seen = hand.hands.after(std::clamp(kFramesToEyes * hand.period, 0.0f, kLongestToEyes));
        input.hands.tracked = true;
        input.hands.aim = place(seen.aim[HandPoses::kRight]);
        input.hands.grip = place(seen.grip[HandPoses::kRight]);
        input.hands.leftTracked = hand.hands.valid[HandPoses::kLeft];
        input.hands.leftGrip = place(seen.grip[HandPoses::kLeft]);
        input.hands.leftAim = place(seen.aim[HandPoses::kLeft]);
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
    bool drawn = false;
    Platform::inFramePool([&] {
        drawn = impl_->preview ? scene && impl_->drawPreview(renderer, submission, heading, stats)
                               : impl_->drawHeadset(renderer, submission, scene, heading, stats);
    });
    return drawn;
}

void Headset::stop() {
    if (impl_->graphics.ready()) impl_->graphics.waitIdle();
    if (!impl_->instance) return;
    if (impl_->running) xrRequestExitSession(impl_->session);
    impl_->destroySession();
    xrDestroyInstance(impl_->instance);
    impl_->instance = XR_NULL_HANDLE;
}

}  // namespace Host::VR
