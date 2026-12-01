// zd_vulkan_spike: the Vulkan backend's spike (docs/after-finishing/vulkan-backend.md, section 5). It is a tool, not the game:
// it opens an SDL3 window with a Vulkan surface and swapchain, and
//   (a) clears and presents frames, and reads one back to check the clear;
//   (b) draws the game's own full-screen passes from the SPIR-V the build keeps (zd/core/gamma.hlsl's ps_DisplayGamma,
//       postprocess/postprocess_downscale.hlsl's PS_Downscale2x2 with its baked sampler) into offscreen targets;
//   (c) draws the downscale pass into the window's swapchain image and reads that back;
// and, on Apple, draws each pass again through Metal with the game's .metallib libraries and prints how many pixels
// differ and by how many levels: the evidence for the per-backend regress tolerance (vulkan-backend.md 6).
//
//   zd_vulkan_spike [--build <dir>] [--frames N] [--validate] [--loader <libvulkan>] [--no-window] [--no-metal]
//                   [--write-invariant <file>] [--check-invariant <folder>]
//                   [--write-invariant <file>]
//
// <dir> is the build directory that made the shaders (the SPIR-V is in <dir>/shaders/hlsl/<library>/<entry>.spv, the Metal
// libraries in <dir>/ZOMBI.app/Contents/Resources/shaders). Exit status 0 when every pass was drawn and the validation layer
// (--validate) said nothing; the numbers are printed, and the tolerance is a decision of the doc, not of this tool.
// Built only with -DZD_VULKAN=ON; not part of the game.
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

#include "Render/Vulkan/Context.h"
#include "Render/Vulkan/Memory.h"
#include "Render/Vulkan/SpirvModule.h"
#include "Render/Vulkan/Swapchain.h"
#include "Tools/VulkanSpike/FullScreenPass.h"
#include "Tools/VulkanSpike/MetalReference.h"
#include "Tools/VulkanSpike/PixelDifference.h"

using namespace Host::Render::Vulkan;
using namespace Host::Render::Vulkan::Spike;
namespace fs = std::filesystem;

namespace {

constexpr u32 kSourceWidth = 640, kSourceHeight = 360;
constexpr u32 kFramesInFlight = 2;
constexpr f32 kClear[4] = {0.2f, 0.4f, 0.6f, 1.0f};

struct Options {
    fs::path build = "engine/build-vk";
    u32 frames = 30;
    bool validate = false;
    bool window = true;
    bool metal = true;
    std::string loader;
    std::string writeInvariant;  // the invariant-marked vs_Copy, written for spirv-val
    std::string invariantDirectory;  // every vertex stage marked, written here (for spirv-val), then the run ends
};

// What the check says: a line per result, and whether any of them failed
struct Report {
    int failures = 0;
    void line(bool ok, const char* name, const std::string& text) {
        std::printf("%-5s %-34s %s\n", ok ? "ok" : "FAIL", name, text.c_str());
        if (!ok) failures++;
    }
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

// One-time command buffers on one pool: record, submit, wait
class Commands {
public:
    bool create(Context& context) {
        VkCommandPoolCreateInfo info{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        info.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        info.queueFamilyIndex = context.queueFamily;
        return context.functions.vkCreateCommandPool(context.device, &info, nullptr, &pool) == VK_SUCCESS;
    }

    void destroy(Context& context) { context.functions.vkDestroyCommandPool(context.device, pool, nullptr); }

    VkCommandBuffer allocate(Context& context) {
        VkCommandBufferAllocateInfo info{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        info.commandPool = pool;
        info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        info.commandBufferCount = 1;
        VkCommandBuffer commands = VK_NULL_HANDLE;
        context.functions.vkAllocateCommandBuffers(context.device, &info, &commands);
        return commands;
    }

    void submitAndWait(Context& context, const std::function<void(VkCommandBuffer)>& record) {
        const FunctionTable& calls = context.functions;
        VkCommandBuffer commands = allocate(context);
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        calls.vkBeginCommandBuffer(commands, &begin);
        record(commands);
        calls.vkEndCommandBuffer(commands);
        VkCommandBufferSubmitInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
        commandInfo.commandBuffer = commands;
        VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
        submit.commandBufferInfoCount = 1;
        submit.pCommandBufferInfos = &commandInfo;
        calls.vkQueueSubmit2(context.queue, 1, &submit, VK_NULL_HANDLE);
        calls.vkQueueWaitIdle(context.queue);
    }

    VkCommandPool pool = VK_NULL_HANDLE;
};

// A layout change with the stages and accesses it orders (synchronization2)
void transition(Context& context, VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to,
                VkPipelineStageFlags2 sourceStage, VkAccessFlags2 sourceAccess, VkPipelineStageFlags2 destinationStage,
                VkAccessFlags2 destinationAccess) {
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = sourceStage;
    barrier.srcAccessMask = sourceAccess;
    barrier.dstStageMask = destinationStage;
    barrier.dstAccessMask = destinationAccess;
    barrier.oldLayout = from;
    barrier.newLayout = to;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dependency.imageMemoryBarrierCount = 1;
    dependency.pImageMemoryBarriers = &barrier;
    context.functions.vkCmdPipelineBarrier2(commands, &dependency);
}

void copyImageToBuffer(Context& context, VkCommandBuffer commands, VkImage image, VkExtent2D extent, VkBuffer buffer) {
    VkBufferImageCopy region{};
    region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    region.imageExtent = {extent.width, extent.height, 1};
    context.functions.vkCmdCopyImageToBuffer(commands, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, buffer, 1, &region);
}

// The source picture on the device, in a sampled image
bool uploadSource(Context& context, Commands& commands, const std::vector<u8>& pixels, Image& image) {
    if (!createImage(context, kSourceWidth, kSourceHeight, VK_FORMAT_R8G8B8A8_UNORM,
                     VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, image))
        return false;
    Buffer staging;
    if (!createBuffer(context, pixels.size(), VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) return false;
    std::memcpy(staging.mapped, pixels.data(), pixels.size());
    commands.submitAndWait(context, [&](VkCommandBuffer cmd) {
        transition(context, cmd, image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_COPY_BIT,
                   VK_ACCESS_2_TRANSFER_WRITE_BIT);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {kSourceWidth, kSourceHeight, 1};
        context.functions.vkCmdCopyBufferToImage(cmd, staging.buffer, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                                 1, &region);
        transition(context, cmd, image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT,
                   VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                   VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    });
    destroyBuffer(context, staging);
    return true;
}

// One pass drawn offscreen at `extent` and read back as BGRA8
bool drawOffscreen(Context& context, Commands& commands, FullScreenPass& pass, const Image& source,
                   const void* uniforms, VkExtent2D extent, std::vector<u8>& bgra) {
    Image target;
    Buffer readback;
    if (!createImage(context, extent.width, extent.height, VK_FORMAT_B8G8R8A8_UNORM,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, target))
        return false;
    const size_t bytes = size_t(extent.width) * extent.height * 4;
    if (!createBuffer(context, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, readback)) return false;
    commands.submitAndWait(context, [&](VkCommandBuffer cmd) {
        transition(context, cmd, target.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        pass.record(context, cmd, target.view, extent, source.view, uniforms);
        transition(context, cmd, target.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        copyImageToBuffer(context, cmd, target.image, extent, readback.buffer);
    });
    bgra.assign(static_cast<const u8*>(readback.mapped), static_cast<const u8*>(readback.mapped) + bytes);
    destroyBuffer(context, readback);
    destroyImage(context, target);
    return true;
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

// A pass that fetches its target: the target starts as `initial`, is read as a subpass input through dynamic rendering's
// local read, and comes back as it is (RGBA16Float)
bool drawFetching(Context& context, Commands& commands, FullScreenPass& pass, const Image& source,
                  const std::vector<u8>& initial, VkExtent2D extent, std::vector<u8>& pixels) {
    Image target;
    Buffer staging, readback;
    if (!createImage(context, extent.width, extent.height, VK_FORMAT_R16G16B16A16_SFLOAT,
                     VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT |
                         VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT,
                     target))
        return false;
    const size_t bytes = size_t(extent.width) * extent.height * 8;
    if (!createBuffer(context, bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, true, staging)) return false;
    if (!createBuffer(context, bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, readback)) return false;
    std::memcpy(staging.mapped, initial.data(), bytes);
    commands.submitAndWait(context, [&](VkCommandBuffer cmd) {
        transition(context, cmd, target.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_COPY_BIT,
                   VK_ACCESS_2_TRANSFER_WRITE_BIT);
        VkBufferImageCopy region{};
        region.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        region.imageExtent = {extent.width, extent.height, 1};
        context.functions.vkCmdCopyBufferToImage(cmd, staging.buffer, target.image,
                                                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
        transition(context, cmd, target.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                   VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        pass.record(context, cmd, target.view, extent, source.view, nullptr);
        transition(context, cmd, target.image, VK_IMAGE_LAYOUT_RENDERING_LOCAL_READ,
                   VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                   VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        copyImageToBuffer(context, cmd, target.image, extent, readback.buffer);
    });
    pixels.assign(static_cast<const u8*>(readback.mapped), static_cast<const u8*>(readback.mapped) + bytes);
    destroyBuffer(context, staging);
    destroyBuffer(context, readback);
    destroyImage(context, target);
    return true;
}

struct PassUnderTest {
    const char* name;
    const char* library;  // shaders/hlsl/<library>/<entry>.spv and shaders/<library>.metallib
    const char* entry;
    i32 uniformBinding;
    u32 uniformBytes;
    i32 samplerBinding;
    SamplerState sampler;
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
        else if (argument == "--no-metal")
            options.metal = false;
        else if (argument == "--write-invariant" && i + 1 < argc)
            options.writeInvariant = argv[++i];
        else if (argument == "--check-invariant" && i + 1 < argc)
            options.invariantDirectory = argv[++i];
        else {
            std::fprintf(
                stderr,
                "usage: zd_vulkan_spike [--build <dir>] [--frames N] [--validate] [--loader <libvulkan>] [--no-window] [--no-metal] [--write-invariant <file>]\n");
            return 2;
        }
    }
    const fs::path spirvRoot = options.build / "shaders" / "hlsl";
    const fs::path metalRoot = options.build / "ZOMBI.app" / "Contents" / "Resources" / "shaders";
    Report report;

    // Every vertex stage of the build, marked: how many have a position to mark (the build's 42), the files for spirv-val
    if (!options.invariantDirectory.empty()) {
        u32 vertexStages = 0, marked = 0;
        fs::create_directories(options.invariantDirectory);
        for (const fs::directory_entry& entry : fs::recursive_directory_iterator(spirvRoot)) {
            if (entry.path().extension() != ".spv") continue;
            std::vector<u32> words = readSpirv(entry.path());
            if (executionModel(words) != 0) continue;
            vertexStages++;
            if (!markPositionInvariant(words)) continue;
            marked++;
            std::string name = fs::relative(entry.path(), spirvRoot).string();
            for (char& c : name) {
                if (c == '/') c = '_';
            }
            if (FILE* out = std::fopen((fs::path(options.invariantDirectory) / name).c_str(), "wb")) {
                std::fwrite(words.data(), 4, words.size(), out);
                std::fclose(out);
            }
        }
        report.line(marked == vertexStages, "invariant positions (all stages)",
                    std::to_string(marked) + " of " + std::to_string(vertexStages) + " vertex stages marked");
        return report.failures == 0 ? 0 : 1;
    }

    // The SPIR-V finishing the Metal chain does at build time: a vertex position marked Invariant (SpirvModule.h)
    {
        std::vector<u32> words = readSpirv(spirvRoot / "core/utils/vs_Copy.spv");
        const bool first = markPositionInvariant(words);
        const bool again = markPositionInvariant(words);
        report.line(first && !again, "invariant position (vs_Copy)",
                    first ? (again ? "marked twice" : "marked once, and a second call leaves it") : "not marked");
        if (!options.writeInvariant.empty()) {
            if (FILE* out = std::fopen(options.writeInvariant.c_str(), "wb")) {
                std::fwrite(words.data(), 4, words.size(), out);
                std::fclose(out);
            }
        }
    }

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
        window = SDL_CreateWindow("zd_vulkan_spike", int(kSourceWidth), int(kSourceHeight), SDL_WINDOW_VULKAN);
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
    std::printf("device     api %u.%u.%u, vendor 0x%04x, %s%s\n", VK_API_VERSION_MAJOR(device.apiVersion),
                VK_API_VERSION_MINOR(device.apiVersion), VK_API_VERSION_PATCH(device.apiVersion), device.vendorId,
                device.type == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? "discrete" : "integrated or other",
                device.portabilitySubset ? ", portability subset (layered on another API)" : "");
    std::printf(
        "features   dynamicRendering %d, localRead %d, sync2 %d, timeline %d, subgroupSizeControl %d, float16 %d, BC %d, aniso %d\n",
        device.dynamicRendering, device.dynamicRenderingLocalRead, device.synchronization2, device.timelineSemaphore,
        device.subgroupSizeControl, device.shaderFloat16, device.textureCompressionBC, device.samplerAnisotropy);
    std::printf(
        "limits     subgroup %u (%u..%u), samplers per stage %u, bound sets %u, allocations %u, D32S8 attachment %d, D24S8 attachment %d\n",
        device.subgroupSize, device.minSubgroupSize, device.maxSubgroupSize, device.maxSamplers,
        device.maxBoundDescriptorSets, device.maxMemoryAllocationCount, device.depthStencil32, device.depthStencil24);
    std::printf("layers    ");
    for (const std::string& layer : device.layers) std::printf(" %s", layer.c_str());
    std::printf("\n");

    Commands commands;
    commands.create(context);
    const std::vector<u8> picture = sourcePicture();
    Image source;
    if (!uploadSource(context, commands, picture, source)) {
        std::fprintf(stderr, "cannot make the source picture\n");
        return 1;
    }

    // ---- (b) the passes, offscreen, against Metal ----
    const PassUnderTest passes[] = {
        {"gamma 1/2.2", "zd/core/gamma", "ps_DisplayGamma", 0, 16, -1, {}},
        {"gamma 1/0.8", "zd/core/gamma", "ps_DisplayGamma", 0, 16, -1, {}},
        {"downscale 2x2 (baked sampler)",
         "postprocess/postprocess_downscale",
         "PS_Downscale2x2",
         2,
         48,
         20,
         {true, false, true, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT}},
    };
    for (const PassUnderTest& under : passes) {
        FullScreenPassDescription description;
        description.vertexSpirv = spirvRoot / "core/utils/vs_Copy.spv";
        description.fragmentSpirv = spirvRoot / under.library / (std::string(under.entry) + ".spv");
        description.uniformBinding = under.uniformBinding;
        description.uniformBytes = under.uniformBytes;
        description.samplerBinding = under.samplerBinding;
        description.sampler = under.sampler;
        FullScreenPass pass;
        if (!pass.create(context, description, error)) {
            report.line(false, under.name, error);
            continue;
        }
        f32 uniforms[12] = {};
        if (std::strstr(under.name, "gamma 1/2.2")) uniforms[0] = 1.0f / 2.2f;
        if (std::strstr(under.name, "gamma 1/0.8")) uniforms[0] = 1.0f / 0.8f;
        if (under.samplerBinding >= 0) uniforms[0] = 1.0f;  // BloomPass.params.x: the scene scale
        const bool downscale = under.samplerBinding >= 0;
        const VkExtent2D extent =
            downscale ? VkExtent2D{kSourceWidth / 2, kSourceHeight / 2} : VkExtent2D{kSourceWidth, kSourceHeight};
        std::vector<u8> vulkan;
        if (!drawOffscreen(context, commands, pass, source, uniforms, extent, vulkan)) {
            report.line(false, under.name, "the offscreen draw failed");
            continue;
        }
        if (!options.metal) {
            report.line(true, under.name, "drawn (no Metal reference asked for)");
        } else {
            ReferencePass reference;
            reference.vertexLibrary = metalRoot / "core/utils.metallib";
            reference.vertexFunction = "vs_Copy";
            reference.fragmentLibrary = metalRoot / (std::string(under.library) + ".metallib");
            reference.fragmentFunction = under.entry;
            reference.sourceWidth = kSourceWidth;
            reference.sourceHeight = kSourceHeight;
            reference.sourceRgba = picture.data();
            reference.uniformSlot = under.uniformBinding;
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
                report.line(true, under.name, describe(difference));
            }
        }
        pass.destroy(context);
    }

    // ---- the shaft composite: a subpass input, framebuffer fetch (core/utils.hlsl's ps_MulConst_Shaft) ----
    if (context.report.dynamicRenderingLocalRead) {
        FullScreenPassDescription description;
        description.vertexSpirv = spirvRoot / "core/utils/vs_Copy.spv";
        description.fragmentSpirv = spirvRoot / "core/utils/ps_MulConst_Shaft.spv";
        description.samplerBinding = 0;
        description.samplerBaked = false;
        description.sampler = {true, false, true, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
        description.attachmentBinding = 0;
        description.targetFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
        FullScreenPass pass;
        const char* name = "shaft composite (input attachment)";
        const VkExtent2D extent{kSourceWidth / 2, kSourceHeight / 2};
        if (!pass.create(context, description, error)) {
            report.line(false, name, error);
        } else {
            const std::vector<u8> scene = scenePicture(extent.width, extent.height);
            std::vector<u8> vulkan;
            if (!drawFetching(context, commands, pass, source, scene, extent, vulkan)) {
                report.line(false, name, "the draw failed");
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
                    report.line(true, name, describe(steps) + " (half-float steps)");
                }
            }
            pass.destroy(context);
        }
    } else {
        report.line(true, "shaft composite (input attachment)",
                    "skipped: the device has no dynamic rendering local read");
    }

    // ---- (a) and (c): the window's frames ----
    if (window) {
        Swapchain swapchain;
        if (!swapchain.create(context, kSourceWidth, kSourceHeight)) {
            report.line(false, "swapchain", "cannot make one");
            return 1;
        }
        std::printf("swapchain  %ux%u, %zu images, B8G8R8A8_UNORM, FIFO\n", swapchain.extent.width,
                    swapchain.extent.height, swapchain.images.size());

        FullScreenPassDescription description;
        description.vertexSpirv = spirvRoot / "core/utils/vs_Copy.spv";
        description.fragmentSpirv = spirvRoot / "postprocess/postprocess_downscale/PS_Downscale2x2.spv";
        description.uniformBinding = 2;
        description.uniformBytes = 48;
        description.samplerBinding = 20;
        description.sampler = {true, false, true, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT};
        FullScreenPass windowPass;
        if (!windowPass.create(context, description, error)) {
            report.line(false, "window pass", error);
            return 1;
        }

        VkCommandBuffer frameCommands[kFramesInFlight];
        VkFence fences[kFramesInFlight];
        VkSemaphore imageAvailable[kFramesInFlight];
        for (u32 i = 0; i < kFramesInFlight; i++) {
            frameCommands[i] = commands.allocate(context);
            VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
            fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
            context.functions.vkCreateFence(context.device, &fenceInfo, nullptr, &fences[i]);
            VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
            context.functions.vkCreateSemaphore(context.device, &semaphoreInfo, nullptr, &imageAvailable[i]);
        }
        Buffer readback;
        const size_t readbackBytes = size_t(swapchain.extent.width) * swapchain.extent.height * 4;
        createBuffer(context, readbackBytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, readback);

        // The clear frames, then the pass frames; the last frame of each kind is read back
        const u32 total = std::max<u32>(options.frames, 4);
        std::vector<u8> clearFrame, passFrame;
        u32 frame = 0;
        for (u32 count = 0; count < total; count++) {
            const bool isClear = count < total / 2;
            const bool lastOfKind = count == total / 2 - 1 || count == total - 1;
            const u32 slot = frame % kFramesInFlight;
            context.functions.vkWaitForFences(context.device, 1, &fences[slot], VK_TRUE, UINT64_MAX);
            u32 index = 0;
            const int acquired = swapchain.acquire(context, imageAvailable[slot], index);
            if (acquired != 0) {
                report.line(false, "acquire", acquired > 0 ? "out of date" : "failed");
                break;
            }
            context.functions.vkResetFences(context.device, 1, &fences[slot]);
            VkCommandBuffer cmd = frameCommands[slot];
            VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
            context.functions.vkBeginCommandBuffer(cmd, &begin);
            transition(context, cmd, swapchain.images[index], VK_IMAGE_LAYOUT_UNDEFINED,
                       VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_NONE, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                       VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
            if (isClear) {
                VkRenderingAttachmentInfo colour{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
                colour.imageView = swapchain.views[index];
                colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                std::memcpy(colour.clearValue.color.float32, kClear, sizeof kClear);
                VkRenderingInfo rendering{VK_STRUCTURE_TYPE_RENDERING_INFO};
                rendering.renderArea = {{0, 0}, swapchain.extent};
                rendering.layerCount = 1;
                rendering.colorAttachmentCount = 1;
                rendering.pColorAttachments = &colour;
                context.functions.vkCmdBeginRendering(cmd, &rendering);
                context.functions.vkCmdEndRendering(cmd);
            } else {
                f32 uniforms[12] = {1.0f};
                windowPass.record(context, cmd, swapchain.views[index], swapchain.extent, source.view, uniforms, slot);
            }
            if (lastOfKind) {
                transition(context, cmd, swapchain.images[index], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                           VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                           VK_ACCESS_2_TRANSFER_READ_BIT);
                copyImageToBuffer(context, cmd, swapchain.images[index], swapchain.extent, readback.buffer);
                transition(context, cmd, swapchain.images[index], VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT,
                           VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE);
            } else {
                transition(context, cmd, swapchain.images[index], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                           VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
                           VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_NONE, VK_ACCESS_2_NONE);
            }
            context.functions.vkEndCommandBuffer(cmd);
            VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
            wait.semaphore = imageAvailable[slot];
            wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
            VkSemaphoreSubmitInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
            signal.semaphore = swapchain.renderFinished[index];
            signal.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            VkCommandBufferSubmitInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
            commandInfo.commandBuffer = cmd;
            VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
            submit.waitSemaphoreInfoCount = 1;
            submit.pWaitSemaphoreInfos = &wait;
            submit.commandBufferInfoCount = 1;
            submit.pCommandBufferInfos = &commandInfo;
            submit.signalSemaphoreInfoCount = 1;
            submit.pSignalSemaphoreInfos = &signal;
            context.functions.vkQueueSubmit2(context.queue, 1, &submit, fences[slot]);
            const int presented = swapchain.present(context, index);
            if (presented < 0) report.line(false, "present", "failed");
            if (lastOfKind) {
                context.functions.vkWaitForFences(context.device, 1, &fences[slot], VK_TRUE, UINT64_MAX);
                std::vector<u8>& into = isClear ? clearFrame : passFrame;
                into.assign(static_cast<const u8*>(readback.mapped),
                            static_cast<const u8*>(readback.mapped) + readbackBytes);
            }
            frame++;
            SDL_Event event;
            while (SDL_PollEvent(&event)) {}
        }
        context.functions.vkDeviceWaitIdle(context.device);

        // (a) the clear: B8G8R8A8, the colour as bytes
        if (!clearFrame.empty()) {
            const u8 expected[4] = {u8(kClear[2] * 255.0f + 0.5f), u8(kClear[1] * 255.0f + 0.5f),
                                    u8(kClear[0] * 255.0f + 0.5f), 255};
            u64 wrong = 0;
            for (size_t i = 0; i < readbackBytes; i += 4) wrong += std::memcmp(&clearFrame[i], expected, 4) != 0;
            report.line(wrong == 0, "clear frame (presented)",
                        std::to_string(wrong) + " pixels differ from the clear colour, of " +
                            std::to_string(readbackBytes / 4));
        }
        // (c) the window pass against Metal at the swapchain's size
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
            reference.uniformSlot = 2;
            reference.uniforms = uniforms;
            reference.uniformBytes = 48;
            reference.targetWidth = swapchain.extent.width;
            reference.targetHeight = swapchain.extent.height;
            std::vector<u8> metal;
            if (!renderMetalReference(reference, metal, error)) {
                report.line(false, "window pass vs Metal", error);
            } else {
                const PixelDifference difference =
                    comparePixels(passFrame.data(), metal.data(), swapchain.extent.width, swapchain.extent.height);
                report.line(true, "window pass vs Metal (presented)", describe(difference));
            }
        }

        destroyBuffer(context, readback);
        for (u32 i = 0; i < kFramesInFlight; i++) {
            context.functions.vkDestroyFence(context.device, fences[i], nullptr);
            context.functions.vkDestroySemaphore(context.device, imageAvailable[i], nullptr);
        }
        windowPass.destroy(context);
        swapchain.destroy(context);
    }

    destroyImage(context, source);
    commands.destroy(context);
    const u32 errors = context.validationErrors, warnings = context.validationWarnings;
    context.destroy();
    if (window) SDL_DestroyWindow(window);
    SDL_Quit();
    if (options.validate)
        report.line(errors == 0 && warnings == 0, "validation layer",
                    std::to_string(errors) + " errors, " + std::to_string(warnings) + " warnings");
    return report.failures == 0 ? 0 : 1;
}
