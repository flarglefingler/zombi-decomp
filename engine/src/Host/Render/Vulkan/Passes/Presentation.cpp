#include "Render/Vulkan/Passes/Presentation.h"
#include "Render/Vulkan/Passes/Runtime.h"
#include "Platform/Sdl/SdlWindow.h"
#include "Overlay/TextBatch.h"
#include <SDL3/SDL_vulkan.h>
#include <chrono>

namespace Host::Render::Vulkan {
Runtime& runtime() {
    static Runtime instance;
    return instance;
}
void Runtime::pause() {
    if (active) {
        vk().vkCmdEndRendering(cmd());
        active->rendering = false;
        active = nullptr;
    }
}
void Runtime::flush() {
    if (tracker.pendingBarriers()) {
        pause();
        tracker.flush(vk(), cmd());
    }
}
void Runtime::readTimes(u32 i) {
    if (!measured[i]) return;
    u64 result[2]{};
    if (vk().vkGetQueryPoolResults(context.device, times, i * 2, 2, sizeof(result), result, sizeof(u64),
                                   VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
        gpuTotal += double(result[1] - result[0]) * context.limits.timestampPeriod / 1e6;
        gpuCount++;
    }
    measured[i] = false;
}
void Runtime::start() {
    if (frame) fail("a previous frame is still open");
    frame = &frames.begin();
    used.clear();
    if (times) {
        readTimes(frame->index);
        vk().vkCmdResetQueryPool(cmd(), times, frame->index * 2, 2);
        vk().vkCmdWriteTimestamp2(cmd(), VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, times, frame->index * 2);
    }
}
void Runtime::submit(bool present, u32 index) {
    pause();
    flush();
    if (times) {
        vk().vkCmdWriteTimestamp2(cmd(), VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT, times, frame->index * 2 + 1);
        measured[frame->index] = true;
    }
    if (!frames.submit(*frame, present, present ? chain.renderFinished[index] : VK_NULL_HANDLE))
        fail("queue submission failed");
    frame = nullptr;
}
void Runtime::shutdown() {
    if (!context.device) return;
    stopCompiler();
    pendingUploads.clear();
    frames.waitIdle();
    Overlay::setTextDrawFunction({});
    frames.destroy();
    if (times) vk().vkDestroyQueryPool(context.device, times, nullptr);
    white = nil;
    cube = nil;
    linear = nil;
    zero = nil;
    device = nil;
    layouts.destroy();
    samplers.destroy();
    shaders.destroy();
    cache.save();
    cache.destroy();
    allocator.destroy();
    context.destroy();
    SDL_Vulkan_UnloadLibrary();
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}

namespace {
DeviceRequest requested;

class WindowPresenter final : public Platform::Sdl::Presenter {
    std::atomic<bool> vsync_{true}, dirty_{false};
    std::atomic<u64> size_{0};
    u32 index_ = 0;
    id<MTLCommandBuffer> commands_;
    bool resize(u32 w, u32 h) {
        auto& r = runtime();
        if (!w || !h) return false;
        r.frames.waitIdle();
        for (auto image : r.chain.images) r.tracker.removeImage(image);
        dirty_ = false;
        if (!r.chain.create(r.context, w, h, vsync_)) {
            dirty_ = true;
            return false;
        }
        for (auto image : r.chain.images) r.tracker.addImage(image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1);
        size_ = (u64(r.chain.extent.width) << 32) | r.chain.extent.height;
        return true;
    }

public:
    DeviceHandle createDevice() override {
        auto& r = runtime();
        if (r.device) return {r.device.raw()};
        if (!SDL_Init(SDL_INIT_VIDEO)) fail(SDL_GetError());
        const char* loader = nullptr;
#ifdef __APPLE__
        auto path = (Platform::resourcesDir().parent_path() / "Frameworks/libMoltenVK.dylib").string();
        loader = path.c_str();
#endif
        if (!SDL_Vulkan_LoadLibrary(loader)) fail(SDL_GetError());
        ContextOptions options;
        options.presentation = true;
        options.getInstanceProcAddr =
            reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
        u32 count = 0;
        auto names = SDL_Vulkan_GetInstanceExtensions(&count);
        if (!names) fail(SDL_GetError());
        options.instanceExtensions.assign(names, names + count);
        options.instanceExtensions.insert(options.instanceExtensions.end(), requested.instanceExtensions.begin(),
                                          requested.instanceExtensions.end());
        options.deviceExtensions = requested.deviceExtensions;
        options.preferredDevice = requested.physicalDevice;
        std::string error;
        FramesOptions frameOptions{32u << 20, 16u << 20, 1024};
        frameOptions.diagnostic = [](const char* message) { LOG_WARN("%s", message); };
        if (!r.context.create(options, error) || !r.allocator.create(r.context, error) ||
            !r.frames.create(r.context, r.allocator, frameOptions, error))
            fail(error);
        r.samplers.create(r.context);
        r.layouts.create(r.context, r.samplers);
        auto dir = Platform::userDataDir();
        r.cache.create(r.context, dir.empty() ? std::filesystem::path{} : dir / "vulkan.cache");
        if (r.context.limits.timestampComputeAndGraphics) {
            VkQueryPoolCreateInfo info{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            info.queryType = VK_QUERY_TYPE_TIMESTAMP;
            info.queryCount = 2 * kFramesInFlight;
            r.vk().vkCreateQueryPool(r.context.device, &info, nullptr, &r.times);
        }
        r.device = makeObject<MTLDevice>();
        LOG_INFO("Vulkan 1.%u: %s (%s)", VK_API_VERSION_MINOR(r.context.report.negotiatedVersion),
                 r.context.report.name.c_str(), r.context.report.driverName.c_str());
        return {r.device.raw()};
    }
    SDL_WindowFlags windowFlags() const override { return SDL_WINDOW_VULKAN; }
    bool attach(SDL_Window* window, bool sync, bool) override {
        auto& r = runtime();
        auto& c = r.context;
        if (!SDL_Vulkan_CreateSurface(window, c.instance, nullptr, &c.surface)) {
            LOG_ERROR("Vulkan surface: %s", SDL_GetError());
            return false;
        }
        VkBool32 supported = 0;
        c.functions.vkGetPhysicalDeviceSurfaceSupportKHR(c.physicalDevice, c.queueFamily, c.surface, &supported);
        if (!supported) return false;
        vsync_ = sync;
        int w, h;
        SDL_GetWindowSizeInPixels(window, &w, &h);
        return resize(w, h);
    }
    void detach() override {
        auto& r = runtime();
        if (commands_) {
            r.submit(true, index_);
            commands_ = nil;
        }
        r.frames.waitIdle();
        size_ = 0;
        for (auto image : r.chain.images) r.tracker.removeImage(image);
        r.chain.destroy(r.context);
        SDL_Vulkan_DestroySurface(r.context.instance, r.context.surface, nullptr);
        r.context.surface = VK_NULL_HANDLE;
    }
    void resized(u32 w, u32 h) override {
        if (w && h) {
            size_ = (u64(w) << 32) | h;
            dirty_ = true;
        }
    }
    void setVsync(bool v) override {
        if (vsync_.exchange(v) != v) dirty_ = true;
    }
    void surfaceSize(u32& w, u32& h) override {
        auto size = size_.load();
        w = u32(size >> 32);
        h = u32(size);
    }
    bool acquire() override {
        auto& r = runtime();
        u32 w, h;
        surfaceSize(w, h);
        if (dirty_ && !resize(w, h)) return false;
        r.start();
        int result = r.chain.acquire(r.context, r.frame->imageAvailable, index_);
        if (result) {
            r.frames.cancel(*r.frame);
            r.frame = nullptr;
            dirty_ = true;
            return false;
        }
        // We clear the acquired image. Order its first layout transition after
        // the image-available wait, including the first frame after resize.
        r.tracker.invalidateImage(r.chain.images[index_], kAcquireStage);
        r.stageTextures();
        commands_ = makeObject<MTLCommandBuffer>();
        commands_->frame = r.frame;
        return true;
    }
    void renderAndPresent(Platform::AppHandler& handler) override {
        drawFrame(0, 0, [&](const auto& target) { handler.render(target); }, true);
    }
    bool drawFrame(u32 w, u32 h, const std::function<void(const Platform::FrameTarget&)>& encode, bool) override {
        auto& r = runtime();
        using Clock = std::chrono::steady_clock;
        const auto start = Clock::now();
        if (!commands_) {
            if (w && h && (r.chain.extent.width != w || r.chain.extent.height != h)) dirty_ = true;
            if (!acquire()) return false;
        }
        auto t = makeObject<MTLTexture>();
        t->width = r.chain.extent.width;
        t->height = r.chain.extent.height;
        t->pixelFormat = r.chain.format;
        auto& im = t->image;
        im.image = r.chain.images[index_];
        im.view = r.chain.views[index_];
        im.width = t->width;
        im.height = t->height;
        im.format = t->pixelFormat;
        im.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
        MTLRenderPassDescriptor pass;
        auto& color = pass.colorAttachments[0];
        color.texture = t;
        color.loadAction = MTLLoadActionClear;
        color.clearColor = MTLClearColorMake(0.07, 0.07, 0.07, 1);
        Platform::FrameTarget target{{commands_.raw()}, {&pass},   PixelFormat::Bgra8Unorm,
                                     t->width,          t->height, {0.07f, 0.07f, 0.07f, 1}};
        const auto acquired = Clock::now();
        encode(target);
        const auto encoded = Clock::now();
        r.tracker.use(im.image, ImageUse::Present);
        r.submit(true, index_);
        commands_ = nil;
        int result = r.chain.present(r.context, index_);
        if (result) dirty_ = true;
        const auto end = Clock::now();
        if (end - start >= std::chrono::milliseconds(250)) {
            using Milliseconds = std::chrono::duration<double, std::milli>;
            LOG_INFO("slow Vulkan frame: acquire and uploads %.1f ms, encode %.1f ms, submit and present %.1f ms",
                     Milliseconds(acquired - start).count(), Milliseconds(encoded - acquired).count(),
                     Milliseconds(end - encoded).count());
        }
        return !result;
    }
};
}  // namespace
void requestDevice(DeviceRequest request) { requested = std::move(request); }
void registerPresenter() {
    static WindowPresenter presenter;
    Platform::Sdl::setPresenter(&presenter);
}
}  // namespace Host::Render::Vulkan
using namespace Host::Render::Vulkan;
id<MTLCommandBuffer> MTLCommandQueue::commandBuffer() {
    auto& r = runtime();
    // Lens dirt restoration may be requested during a draw. Keep it on the
    // enclosing command buffer so its dispatch precedes the first sample.
    auto command = makeObject<MTLCommandBuffer>();
    command->nested = r.frame != nullptr;
    if (!command->nested) {
        r.start();
        r.stageTextures();
    }
    command->frame = r.frame;
    return command;
}
void MTLCommandBuffer::addCompletedHandler(std::function<void()> f) { frame->retire(std::move(f)); }
void MTLCommandBuffer::commit() {
    if (!nested) runtime().submit();
}
void MTLCommandBuffer::waitUntilCompleted() { runtime().frames.wait(*frame); }
bool savePixels(const std::string& path, void* data, u32 w, u32 h, bool rgba) {
    auto* surface = SDL_CreateSurfaceFrom(w, h, rgba ? SDL_PIXELFORMAT_RGBA32 : SDL_PIXELFORMAT_BGRA32, data, w * 4);
    if (!surface) return false;
    bool ok = SDL_SavePNG(surface, path.c_str());
    SDL_DestroySurface(surface);
    return ok;
}
