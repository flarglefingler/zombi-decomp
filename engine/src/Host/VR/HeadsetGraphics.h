#pragma once

#include <memory>
#include <string>
#include <vector>

#include <openxr/openxr.h>

#include "Gear/Math/Math.h"
#include "Platform/Platform.h"
#include "VR/EyeOverlay.h"

// HeadsetGraphics: what the headset view needs of the build's graphics backend: OpenXR's binding to it, the images the eyes are
// drawn into, and the few commands of its own. Metal/HeadsetGraphics.mm or Vulkan/HeadsetGraphics.cpp, one a build. Ours, not
// the game's. The drawing thread's, but for `prepare`.
namespace Host::VR {

// An image to draw into and to sample, 8 bits a channel with display-encoded colours. Kept by the HeadsetGraphics
struct EyeImage {
    Render::TextureHandle texture;
    u32 width = 0, height = 0;
    u64 runtimeImage = 0;  // Vulkan: the runtime's own image, which `commit` copies this one to

    explicit operator bool() const { return bool(texture); }
};

struct GpuTimes {
    u32 frames = 0;
    f64 seconds = 0;  // all of them
    f32 last = 0;     // the last one's
};

class HeadsetGraphics {
public:
    HeadsetGraphics();
    ~HeadsetGraphics();
    HeadsetGraphics(const HeadsetGraphics&) = delete;
    HeadsetGraphics& operator=(const HeadsetGraphics&) = delete;

    // The OpenXR extension that binds a session to the backend
    static const char* extension();

    // Before the renderer's device is made: what the headset's runtime asks of that device
    static bool prepare(XrInstance instance, XrSystemId system);

    // The window's queue is there to draw with
    bool ready() const;

    XrResult createSession(XrInstance instance, XrSystemId system, XrSession& session);

    // The format of the runtime's images among those it offers; false when none fits
    bool chooseFormat(const std::vector<i64>& offered, i64& format);

    // What the images it asks of the runtime are for
    static XrSwapchainUsageFlags swapchainUsage();

    bool swapchainImages(XrSwapchain swapchain, u32 width, u32 height, std::vector<EyeImage>& images);

    EyeImage makeImage(u32 width, u32 height, bool mipmapped = false);
    void drop(EyeImage& image);

    // A frame of the headset's own, apart from the window's. `commit` hands the runtime the images that were drawn
    Render::CommandBufferHandle begin();
    void commit(Render::CommandBufferHandle commands, const std::vector<EyeImage>& drawn);

    // The image as a pass; good until the frame after the next
    Platform::FrameTarget target(Render::CommandBufferHandle commands, const EyeImage& image);

    void clear(Render::CommandBufferHandle commands, const EyeImage& image);
    void makeMipmaps(Render::CommandBufferHandle commands, const EyeImage& image);
    void copy(Render::CommandBufferHandle commands, const EyeImage& from, const Platform::FrameTarget& to, u32 x);

    // EyeOverlay::draw, `depth` as Renderer::drawEyes gives it, null for nothing in front
    void overlay(Render::CommandBufferHandle commands, const EyeImage& image, void* depth,
                 const Gear::Mat4& viewProjection, Gear::Vec3 eye, const OverlayFrame& frame);

    // Until at most one of the headset's frames is on the GPU
    void waitForRoom();
    void waitIdle();

    // The GPU's time of these commands counts in the next `takeTimes`
    void measure(Render::CommandBufferHandle commands);
    GpuTimes takeTimes();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace Host::VR
