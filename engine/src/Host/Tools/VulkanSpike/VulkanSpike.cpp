// zd_vulkan_spike: the Vulkan backend's check tool (docs/after-finishing/vulkan-backend.md, section 5). It is a tool, not the
// game. Where the first spike (step V0) held its own throwaway Vulkan code, this one runs the backend's: every check goes
// through Render/Vulkan (the Context, the Allocator over VMA, the frames in flight, the constant ring and the staging
// buffer, the state tracker's barriers, the shader library with its finished SPIR-V, the reflected descriptor layouts, the
// pipeline builder with the persisted cache), and on Apple draws each full-screen pass again through Metal and counts the
// pixels that differ.
//
//   zd_vulkan_spike [--build <dir>] [--frames N] [--validate] [--loader <libvulkan>] [--no-window] [--visible]
//                   [--no-metal] [--cache-dir <dir>] [--expect-cache] [--stress N] [--no-recreate]
//
// <dir> is the build directory that made the shaders (the finished SPIR-V is in <dir>/shaders/vulkan/<library>/<entry>.spv
// with its .finish, the Metal libraries in <dir>/ZOMBI.app/Contents/Resources/shaders). The window is hidden unless
// --visible; --cache-dir is where the pipeline cache lives (ZD_CONFIG_DIR, else <dir>/spike-config); --expect-cache fails
// the run when the cache the last run saved was not loaded. Exit status 0 when every check passed, the passes match Metal
// to the pixel (when Metal is asked for) and the validation layer (--validate) said nothing.
// Built only with -DZD_VULKAN=ON; not part of the game.
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "Gear/Logging/DebugSwitches.h"
#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/Frame/Frames.h"
#include "Render/Vulkan/Frame/Uploader.h"
#include "Render/Vulkan/Swapchain.h"
#include "Tools/VulkanSpike/BackendChecks.h"
#include "Tools/VulkanSpike/FullScreenPass.h"
#include "Tools/VulkanSpike/MetalReference.h"
#include "Tools/VulkanSpike/PixelDifference.h"
#include "Tools/VulkanSpike/Report.h"
#include "Tools/VulkanSpike/SpikeHelpers.h"

using namespace Host::Render::Vulkan;
using namespace Host::Render::Vulkan::Spike;
namespace fs = std::filesystem;

namespace {

constexpr u32 kSourceWidth = 640, kSourceHeight = 360;
constexpr f32 kClear[4] = {0.2f, 0.4f, 0.6f, 1.0f};

struct Options {
    fs::path build = "engine/build-vk";
    u32 frames = 30;
    bool validate = false;
    bool window = true;
    bool visible = false;
    bool metal = true;
    bool recreate = true;
    bool expectCache = false;
    u32 stress = 3000;
    std::string loader;
    std::string cacheDirectory;
};

// The source picture of every pass: a ramp in red and green and a hash in blue, so every level is met
std::vector<u8> sourcePicture() {
    std::vector<u8> pixels(size_t(kSourceWidth) * kSourceHeight * 4);
    for (u32 y = 0; y < kSourceHeight; y++) {
        for (u32 x = 0; x < kSourceWidth; x++) {
            u8* pixel = &pixels[(size_t(y) * kSourceWidth + x) * 4];
            u32 hash = (x * 73856093u) ^ (y * 19349663u);
            hash ^= hash >> 13;
            hash *= 0x5bd1e995u;
            pixel[0] = u8(x * 255 / (kSourceWidth - 1));
            pixel[1] = u8(y * 255 / (kSourceHeight - 1));
            pixel[2] = u8(hash >> 24);
            pixel[3] = 255;
        }
    }
    return pixels;
}

// A float as a half's bits (round to nearest; the values here are small and positive)
u16 halfBits(f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, 4);
    const u32 exponent = (bits >> 23) & 0xFFu;
    if (exponent < 113) return 0;  // below the half's normal range: the picture has no such values
    const u32 mantissa = bits & 0x7FFFFFu;
    u32 half = ((exponent - 112) << 10) | (mantissa >> 13);
    if (mantissa & 0x1000u) half++;  // round half up: good enough for a test picture
    return u16(half);
}

// The shaft composite's scene: an HDR picture (0 to 4, the packed range) in RGBA16Float
std::vector<u8> scenePicture(u32 width, u32 height) {
    std::vector<u8> pixels(size_t(width) * height * 8);
    for (u32 y = 0; y < height; y++) {
        for (u32 x = 0; x < width; x++) {
            u32 hash = (x * 2654435761u) ^ (y * 40503u);
            hash ^= hash >> 15;
            hash *= 0x2c1b3c6du;
            const f32 values[4] = {f32(x) / f32(width) * 3.9f, f32(y) / f32(height) * 3.9f,
                                   f32(hash >> 24) / 255.0f * 3.9f, 1.0f};
            u16* out = reinterpret_cast<u16*>(&pixels[(size_t(y) * width + x) * 8]);
            for (int channel = 0; channel < 4; channel++) out[channel] = halfBits(values[channel]);
        }
    }
    return pixels;
}

// One pass drawn offscreen at `extent` (the target starts as `initial` for a pass that fetches it) and read back
bool drawOffscreen(Services& services, Uploader& uploader, FullScreenPass& pass, VkFormat format, const Image& source,
                   const void* uniforms, VkExtent2D extent, const std::vector<u8>* initial, std::vector<u8>& pixels,
                   std::string& error) {
    const bool fetch = initial != nullptr;
    const u32 texel = format == VK_FORMAT_R16G16B16A16_SFLOAT ? 8 : 4;
    Image target;
    Buffer readback;
    VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    if (fetch) usage |= VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    const size_t bytes = size_t(extent.width) * extent.height * texel;
    if (!makeImage(services, extent.width, extent.height, format, usage, target) ||
        !makeBuffer(services, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemoryUse::Readback, readback)) {
        error = "cannot make the target";
        return false;
    }
    const bool ran = runFrame(services, [&](Frame& frame) {
        if (fetch && !uploader.uploadImage(frame, target, 0, 0, initial->data(), bytes)) return false;
        if (!pass.record(services, frame, target.image, target.view, extent, source, uniforms, error)) return false;
        copyImageToBuffer(services, frame, target, extent, readback.buffer);
        return true;
    });
    services.allocator.invalidate(readback);
    if (ran) pixels.assign(static_cast<const u8*>(readback.mapped), static_cast<const u8*>(readback.mapped) + bytes);
    dropBuffer(services, readback);
    dropImage(services, target);
    return ran;
}

const char* presentModeName(VkPresentModeKHR mode) {
    switch (mode) {
        case VK_PRESENT_MODE_IMMEDIATE_KHR:
            return "IMMEDIATE";
        case VK_PRESENT_MODE_MAILBOX_KHR:
            return "MAILBOX";
        case VK_PRESENT_MODE_FIFO_KHR:
            return "FIFO";
        case VK_PRESENT_MODE_FIFO_RELAXED_KHR:
            return "FIFO_RELAXED";
        default:
            return "another present mode";
    }
}

struct PassUnderTest {
    const char* name;
    const char* library;
    const char* entry;
    u32 uniformBytes;
    f32 first;  // the constant block's first float
    bool downscale;  // half size, and the baked sampler
    bool expectWhite;  // gamma 0: pow(x, 0) is 1 for every x, 0 included
};

}  // namespace

int main(int argc, char** argv) {
    Options options;
    for (int i = 1; i < argc; i++) {
        const std::string argument = argv[i];
        if (argument == "--build" && i + 1 < argc)
            options.build = argv[++i];
        else if (argument == "--frames" && i + 1 < argc)
            options.frames = u32(std::atoi(argv[++i]));
        else if (argument == "--validate")
            options.validate = true;
        else if (argument == "--loader" && i + 1 < argc)
            options.loader = argv[++i];
        else if (argument == "--no-window")
            options.window = false;
        else if (argument == "--visible")
            options.visible = true;
        else if (argument == "--no-metal")
            options.metal = false;
        else if (argument == "--no-recreate")
            options.recreate = false;
        else if (argument == "--expect-cache")
            options.expectCache = true;
        else if (argument == "--cache-dir" && i + 1 < argc)
            options.cacheDirectory = argv[++i];
        else if (argument == "--stress" && i + 1 < argc)
            options.stress = u32(std::atoi(argv[++i]));
        else {
            std::fprintf(
                stderr,
                "usage: zd_vulkan_spike [--build <dir>] [--frames N] [--validate] [--loader <libvulkan>] [--no-window] "
                "[--visible] [--no-metal] [--cache-dir <dir>] [--expect-cache] [--stress N] [--no-recreate]\n");
            return 2;
        }
    }

    const fs::path metalRoot = options.build / "ZOMBI.app" / "Contents" / "Resources" / "shaders";
    const fs::path spirvRoot =
        fs::exists(metalRoot / "core/utils.index") ? metalRoot : options.build / "app" / "resources" / "shaders";
    if (!fs::exists(metalRoot / "core/utils.metallib")) options.metal = false;
    Report report;

    // No device needed: the barrier inference
    checkStateTracker(report);

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    // The loader: SDL's own search first, then the path given, then the place Homebrew puts it
    bool loaded = SDL_Vulkan_LoadLibrary(options.loader.empty() ? nullptr : options.loader.c_str());
    if (!loaded) loaded = SDL_Vulkan_LoadLibrary("/opt/homebrew/lib/libvulkan.dylib");
    if (!loaded) {
        std::fprintf(stderr, "no Vulkan loader: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window* window = nullptr;
    if (options.window) {
        window = SDL_CreateWindow("zd_vulkan_spike", int(kSourceWidth), int(kSourceHeight),
                                  SDL_WINDOW_VULKAN | (options.visible ? 0 : SDL_WINDOW_HIDDEN));
        if (!window) {
            std::fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
            return 1;
        }
    }

    ContextOptions contextOptions;
    contextOptions.getInstanceProcAddr =
        reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_Vulkan_GetVkGetInstanceProcAddr());
    contextOptions.validation = options.validate;
    u32 extensionCount = 0;
    if (window) {
        const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&extensionCount);
        for (u32 i = 0; i < extensionCount; i++) contextOptions.instanceExtensions.push_back(extensions[i]);
        contextOptions.createSurface = [window](VkInstance instance) {
            VkSurfaceKHR surface = VK_NULL_HANDLE;
            if (!SDL_Vulkan_CreateSurface(window, instance, nullptr, &surface))
                std::fprintf(stderr, "SDL_Vulkan_CreateSurface: %s\n", SDL_GetError());
            return surface;
        };
    }
    Context context;
    std::string error;
    if (!context.create(contextOptions, error)) {
        std::fprintf(stderr, "Vulkan: %s\n", error.c_str());
        return 1;
    }
    const DeviceReport& device = context.report;
    std::printf("driver     %s %s (%s), Vulkan instance %u.%u.%u\n", device.driverName.c_str(),
                device.driverInfo.c_str(), device.name.c_str(), VK_API_VERSION_MAJOR(device.instanceVersion),
                VK_API_VERSION_MINOR(device.instanceVersion), VK_API_VERSION_PATCH(device.instanceVersion));
    std::printf("device     api %u.%u.%u, vendor 0x%04x device 0x%04x, %s%s\n", VK_API_VERSION_MAJOR(device.apiVersion),
                VK_API_VERSION_MINOR(device.apiVersion), VK_API_VERSION_PATCH(device.apiVersion), device.vendorId,
                device.deviceId,
                device.type == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? "discrete" : "integrated or other",
                device.portabilitySubset ? ", portability subset (layered on another API)" : "");
    std::printf(
        "features   dynamicRendering %d, localRead %d, sync2 %d, timeline %d, subgroupSizeControl %d, fullSubgroups %d, float16 %d, BC %d, aniso %d, memoryBudget %d\n",
        device.dynamicRendering, device.dynamicRenderingLocalRead, device.synchronization2, device.timelineSemaphore,
        device.subgroupSizeControl, device.computeFullSubgroups, device.shaderFloat16, device.textureCompressionBC,
        device.samplerAnisotropy, device.memoryBudget);
    std::printf(
        "limits     subgroup %u (%u..%u), samplers per stage %u, bound sets %u, allocations %u, uniform offset alignment %llu, D32S8 attachment %d, D24S8 attachment %d\n",
        device.subgroupSize, device.minSubgroupSize, device.maxSubgroupSize, device.maxSamplers,
        device.maxBoundDescriptorSets, device.maxMemoryAllocationCount,
        (unsigned long long)context.limits.minUniformBufferOffsetAlignment, device.depthStencil32,
        device.depthStencil24);
    std::printf("layers    ");
    for (const std::string& layer : device.layers) std::printf(" %s", layer.c_str());
    std::printf("\n");

    // The backend's pieces
    Allocator allocator;
    if (!allocator.create(context, error)) {
        std::fprintf(stderr, "allocator: %s\n", error.c_str());
        return 1;
    }
    checkAllocator(report, context, allocator, options.stress);
    checkRings(report, context, allocator);

    Frames frames;
    if (!frames.create(context, allocator, FramesOptions(), error)) {
        std::fprintf(stderr, "frames: %s\n", error.c_str());
        return 1;
    }
    StateTracker tracker;
    ShaderLibrary shaders;
    shaders.create(context, spirvRoot, options.build / "shaders" / "vulkan");
    SamplerCache samplers;
    samplers.create(context);
    PipelineLayouts layouts;
    layouts.create(context, samplers);
    PipelineCache cache;
    fs::path cacheDirectory = options.cacheDirectory;
    if (cacheDirectory.empty()) {
        const char* configured = Gear::switchGet("ZD_CONFIG_DIR");
        cacheDirectory = configured && *configured ? fs::path(configured) : options.build / "spike-config";
    }
    fs::create_directories(cacheDirectory);
    const fs::path cacheFile = cacheDirectory / "vulkan_pipelines.cache";
    cache.create(context, cacheFile);
    if (options.expectCache)
        report.line(cache.status().loaded, "pipeline cache from the last run",
                    cache.status().loaded ? "loaded " + std::to_string(cache.status().loadedBytes) + " bytes"
                                          : "not loaded: " + cache.status().rejected);
    Services services{context, allocator, frames, tracker, shaders, samplers, layouts, cache};
    Uploader uploader(context, allocator, tracker);

    checkFrames(report, services);
    checkUploads(report, services, uploader);
    checkShaderLibrary(report, services);
    for (const auto& [library, entry] : {std::pair<const char*, const char*>{"zd/core/gamma", "ps_DisplayGamma"},
                                         {"postprocess/postprocess_downscale", "PS_Downscale2x2"},
                                         {"zd/lighting/lightCulling", "cs_cull_lights"}}) {
        if (const ShaderEntry* entryPtr = shaders.load(library, entry, error)) printReflection(report, *entryPtr);
    }
    checkComputePipelines(report, services, uploader);

    // The source picture on the device
    const std::vector<u8> picture = sourcePicture();
    Image source;
    if (!makeImage(services, kSourceWidth, kSourceHeight, VK_FORMAT_R8G8B8A8_UNORM,
                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, source) ||
        !runFrame(services, [&](Frame& frame) {
            return uploader.uploadImage(frame, source, 0, 0, picture.data(), picture.size());
        })) {
        std::fprintf(stderr, "cannot make the source picture\n");
        return 1;
    }

    // ---- the passes, offscreen, against Metal ----
    const PassUnderTest passes[] = {
        {"gamma 1/2.2", "zd/core/gamma", "ps_DisplayGamma", 16, 1.0f / 2.2f, false, false},
        {"gamma 1/0.8", "zd/core/gamma", "ps_DisplayGamma", 16, 1.0f / 0.8f, false, false},
        {"gamma 0 (the Pow guard)", "zd/core/gamma", "ps_DisplayGamma", 16, 0.0f, false, true},
        {"downscale 2x2 (baked sampler)", "postprocess/postprocess_downscale", "PS_Downscale2x2", 48, 1.0f, true,
         false},
    };
    for (const PassUnderTest& under : passes) {
        FullScreenPassDescription description;
        description.library = under.library;
        description.entry = under.entry;
        description.uniformBytes = under.uniformBytes;
        FullScreenPass pass;
        if (!pass.create(services, description, error)) {
            report.line(false, under.name, error);
            continue;
        }
        f32 uniforms[12] = {};
        uniforms[0] = under.first;
        const VkExtent2D extent =
            under.downscale ? VkExtent2D{kSourceWidth / 2, kSourceHeight / 2} : VkExtent2D{kSourceWidth, kSourceHeight};
        std::vector<u8> vulkan;
        if (!drawOffscreen(services, uploader, pass, VK_FORMAT_B8G8R8A8_UNORM, source, uniforms, extent, nullptr,
                           vulkan, error)) {
            report.line(false, under.name, "the offscreen draw failed: " + error);
            pass.destroy(services);
            continue;
        }
        if (under.expectWhite) {
            // pow(x, 0) = 1 for every x, 0 included (the source has red 0 down its first column and green 0 along its first row)
            u64 notWhite = 0;
            for (size_t i = 0; i < vulkan.size(); i += 4)
                notWhite += vulkan[i] != 255 || vulkan[i + 1] != 255 || vulkan[i + 2] != 255;
            report.line(notWhite == 0, under.name,
                        std::to_string(notWhite) + " of " + std::to_string(vulkan.size() / 4) +
                            " pixels are not white");
        }
        if (!options.metal) {
            if (!under.expectWhite) report.line(true, under.name, "drawn (no Metal reference asked for)");
        } else {
            ReferencePass reference;
            reference.vertexLibrary = metalRoot / "core/utils.metallib";
            reference.vertexFunction = "vs_Copy";
            reference.fragmentLibrary = metalRoot / (std::string(under.library) + ".metallib");
            reference.fragmentFunction = under.entry;
            reference.sourceWidth = kSourceWidth;
            reference.sourceHeight = kSourceHeight;
            reference.sourceRgba = picture.data();
            const LayoutBinding* constants = pass.layout()->first(0, DescriptorKind::UniformBuffer);
            reference.uniformSlot = constants ? i32(constants->binding) : -1;
            reference.uniforms = uniforms;
            reference.uniformBytes = under.uniformBytes;
            reference.targetWidth = extent.width;
            reference.targetHeight = extent.height;
            std::vector<u8> metal;
            if (!renderMetalReference(reference, metal, error)) {
                report.line(false, under.name, "Metal reference: " + error);
            } else {
                const PixelDifference difference =
                    comparePixels(vulkan.data(), metal.data(), extent.width, extent.height);
                report.line(difference.differing == 0, under.expectWhite ? "gamma 0 vs Metal" : under.name,
                            describe(difference));
            }
        }
        pass.destroy(services);
    }

    // ---- the shaft composite: a subpass input, framebuffer fetch (core/utils.hlsl's ps_MulConst_Shaft) ----
    if (context.report.dynamicRenderingLocalRead) {
        FullScreenPassDescription description;
        description.library = "core/utils";
        description.entry = "ps_MulConst_Shaft";
        description.targetFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
        description.fetchesTarget = true;
        description.hostSampler.minFilter = description.hostSampler.magFilter = VK_FILTER_LINEAR;
        FullScreenPass pass;
        const char* name = "shaft composite (input attachment)";
        const VkExtent2D extent{kSourceWidth / 2, kSourceHeight / 2};
        if (!pass.create(services, description, error)) {
            report.line(false, name, error);
        } else {
            const std::vector<u8> scene = scenePicture(extent.width, extent.height);
            std::vector<u8> vulkan;
            if (!drawOffscreen(services, uploader, pass, VK_FORMAT_R16G16B16A16_SFLOAT, source, nullptr, extent, &scene,
                               vulkan, error)) {
                report.line(false, name, "the draw failed: " + error);
            } else if (comparePixels(vulkan.data(), scene.data(), extent.width, extent.height * 2).differing == 0) {
                report.line(false, name, "the target came back as it went in: the shader did not run");
            } else if (!options.metal) {
                report.line(true, name, "drawn (no Metal reference asked for)");
            } else {
                ReferencePass reference;
                reference.vertexLibrary = metalRoot / "core/utils.metallib";
                reference.vertexFunction = "vs_Copy";
                reference.fragmentLibrary = metalRoot / "core/utils.metallib";
                reference.fragmentFunction = "ps_MulConst_Shaft";
                reference.sourceWidth = kSourceWidth;
                reference.sourceHeight = kSourceHeight;
                reference.sourceRgba = picture.data();
                reference.targetWidth = extent.width;
                reference.targetHeight = extent.height;
                reference.fetchesTarget = true;
                reference.targetInitial = scene.data();
                std::vector<u8> metal;
                if (!renderMetalReference(reference, metal, error)) {
                    report.line(false, name, "Metal reference: " + error);
                } else {
                    const PixelDifference steps =
                        compareHalfPixels(vulkan.data(), metal.data(), extent.width, extent.height);
                    report.line(steps.differing == 0, name, describe(steps) + " (half-float steps)");
                }
            }
            pass.destroy(services);
        }
    } else {
        report.line(true, "shaft composite (input attachment)",
                    "skipped: the device has no dynamic rendering local read");
    }

    // ---- the window's frames: clear, then the downscale pass, through three frames in flight ----
    if (window) {
        Swapchain swapchain;
        if (!swapchain.create(context, kSourceWidth, kSourceHeight)) {
            report.line(false, "swapchain", "cannot make one");
            return 1;
        }
        const auto addImages = [&] {
            for (VkImage image : swapchain.images) tracker.addImage(image, VK_IMAGE_ASPECT_COLOR_BIT, 1, 1);
        };
        const auto removeImages = [&] {
            for (VkImage image : swapchain.images) tracker.removeImage(image);
        };
        addImages();
        std::printf("swapchain  %ux%u, %zu images, B8G8R8A8_UNORM, %s\n", swapchain.extent.width,
                    swapchain.extent.height, swapchain.images.size(), presentModeName(swapchain.presentMode));

        FullScreenPassDescription description;
        description.library = "postprocess/postprocess_downscale";
        description.entry = "PS_Downscale2x2";
        description.uniformBytes = 48;
        FullScreenPass windowPass;
        if (!windowPass.create(services, description, error)) {
            report.line(false, "window pass", error);
            return 1;
        }
        Buffer readback;
        const size_t readbackBytes = size_t(kSourceWidth) * kSourceHeight * 4;
        makeBuffer(services, readbackBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemoryUse::Readback, readback);

        // The clear frames, then the pass frames; the last frame of each kind is read back. Half-way the swapchain is made
        // again, smaller (the window was resized): the old one is the new one's oldSwapchain.
        const u32 total = std::max<u32>(options.frames, 6);
        std::vector<u8> clearFrame, passFrame;
        VkExtent2D clearExtent{}, passExtent{};
        u32 recreated = 0;
        bool acquireFailed = false;
        for (u32 count = 0; count < total; count++) {
            const bool isClear = count < total / 2;
            const bool lastOfKind = count == total / 2 - 1 || count == total - 1;
            if (options.recreate && count == total / 2) {
                frames.waitIdle();
                removeImages();
                const u32 width = kSourceWidth * 3 / 4, height = kSourceHeight * 3 / 4;
                if (window) SDL_SetWindowSize(window, int(width), int(height));
                if (!swapchain.create(context, width, height)) {
                    report.line(false, "swapchain recreate", "cannot make the new one");
                    break;
                }
                addImages();
                recreated++;
            }
            Frame& frame = frames.begin();
            u32 index = 0;
            const int acquired = swapchain.acquire(context, frame.imageAvailable, index);
            if (acquired != 0) {
                frames.cancel(frame);
                acquireFailed = true;
                report.line(false, "acquire",
                            acquired > 0
                                ? "the swapchain is out of date"
                                : "no image came from the window system within 5 s (a window that is not shown?)");
                break;
            }
            // The acquired image's contents are dropped; its first use waits for the image-available semaphore's stage
            tracker.invalidateImage(swapchain.images[index], VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
            Image view;  // the swapchain image as the pass's target
            view.image = swapchain.images[index];
            view.view = swapchain.views[index];
            view.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
            if (isClear) {
                tracker.use(view.image, ImageUse::ColorAttachment);
                tracker.flush(context.functions, frame.commands);
                VkRenderingAttachmentInfo colour{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                colour.imageView = view.view;
                colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                std::memcpy(colour.clearValue.color.float32, kClear, sizeof kClear);
                VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
                rendering.renderArea = {{0, 0}, swapchain.extent};
                rendering.layerCount = 1;
                rendering.colorAttachmentCount = 1;
                rendering.pColorAttachments = &colour;
                context.functions.vkCmdBeginRendering(frame.commands, &rendering);
                context.functions.vkCmdEndRendering(frame.commands);
            } else {
                f32 uniforms[12] = {1.0f};
                std::string passError;
                if (!windowPass.record(services, frame, view.image, view.view, swapchain.extent, source, uniforms,
                                       passError)) {
                    report.line(false, "window pass", passError);
                    frames.cancel(frame);
                    break;
                }
            }
            if (lastOfKind) copyImageToBuffer(services, frame, view, swapchain.extent, readback.buffer);
            tracker.use(view.image, ImageUse::Present);
            tracker.flush(context.functions, frame.commands);
            frames.submit(frame, true, swapchain.renderFinished[index]);
            const int presented = swapchain.present(context, index);
            if (presented < 0) report.line(false, "present", "failed");
            if (lastOfKind) {
                frames.wait(frame);
                allocator.invalidate(readback);
                std::vector<u8>& into = isClear ? clearFrame : passFrame;
                const size_t bytes = size_t(swapchain.extent.width) * swapchain.extent.height * 4;
                into.assign(static_cast<const u8*>(readback.mapped), static_cast<const u8*>(readback.mapped) + bytes);
                (isClear ? clearExtent : passExtent) = swapchain.extent;
            }
            SDL_Event event;
            while (SDL_PollEvent(&event)) {}
        }
        frames.waitIdle();
        if (!acquireFailed)
            report.line(true, "window frames (3 in flight)",
                        std::to_string(total) + " frames, " + std::to_string(recreated) + " swapchain recreation, " +
                            std::to_string(tracker.totalBarriers()) + " barriers the tracker has emitted so far");

        // the clear: B8G8R8A8, the colour as bytes
        if (!clearFrame.empty()) {
            const u8 expected[4] = {u8(kClear[2] * 255.0f + 0.5f), u8(kClear[1] * 255.0f + 0.5f),
                                    u8(kClear[0] * 255.0f + 0.5f), 255};
            u64 wrong = 0;
            const size_t bytes = size_t(clearExtent.width) * clearExtent.height * 4;
            for (size_t i = 0; i < bytes; i += 4) wrong += std::memcmp(&clearFrame[i], expected, 4) != 0;
            report.line(wrong == 0, "clear frame (presented)",
                        std::to_string(wrong) + " pixels differ from the clear colour, of " +
                            std::to_string(bytes / 4));
        }
        // the window pass against Metal at the swapchain's size
        if (!passFrame.empty() && options.metal) {
            f32 uniforms[12] = {1.0f};
            ReferencePass reference;
            reference.vertexLibrary = metalRoot / "core/utils.metallib";
            reference.vertexFunction = "vs_Copy";
            reference.fragmentLibrary = metalRoot / "postprocess/postprocess_downscale.metallib";
            reference.fragmentFunction = "PS_Downscale2x2";
            reference.sourceWidth = kSourceWidth;
            reference.sourceHeight = kSourceHeight;
            reference.sourceRgba = picture.data();
            const LayoutBinding* constants = windowPass.layout()->first(0, DescriptorKind::UniformBuffer);
            reference.uniformSlot = constants ? i32(constants->binding) : -1;
            reference.uniforms = uniforms;
            reference.uniformBytes = 48;
            reference.targetWidth = passExtent.width;
            reference.targetHeight = passExtent.height;
            std::vector<u8> metal;
            if (!renderMetalReference(reference, metal, error)) {
                report.line(false, "window pass vs Metal", error);
            } else {
                const PixelDifference difference =
                    comparePixels(passFrame.data(), metal.data(), passExtent.width, passExtent.height);
                report.line(difference.differing == 0, "window pass vs Metal (presented)", describe(difference));
            }
        }
        dropBuffer(services, readback);
        windowPass.destroy(services);
        removeImages();
        swapchain.destroy(context);
    }

    // The pipeline cache is saved once the run's pipelines are made
    checkPipelineCache(report, services, cacheFile);

    frames.waitIdle();
    dropImage(services, source);
    layouts.destroy();
    samplers.destroy();
    shaders.destroy();
    cache.destroy();
    frames.destroy();
    allocator.destroy();
    const u32 errors = context.validationErrors, warnings = context.validationWarnings;
    context.destroy();
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    if (options.validate)
        report.line(errors == 0 && warnings == 0, "validation layer",
                    std::to_string(errors) + " errors, " + std::to_string(warnings) + " warnings");
    return report.failures == 0 ? 0 : 1;
}
