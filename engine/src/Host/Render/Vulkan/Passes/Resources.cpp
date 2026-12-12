#include "Render/Vulkan/Passes/Runtime.h"
#include "Render/ShaderManifest.h"
#include <algorithm>
#include <cstring>
#include <cmath>
#include <chrono>
using namespace Host::Render::Vulkan;

void gpuObjectRetain(void* p) {
    if (p) ++static_cast<PassObject*>(p)->refs;
}
void gpuObjectRelease(void* p) {
    if (p && !--static_cast<PassObject*>(p)->refs) delete static_cast<PassObject*>(p);
}
long gpuObjectRetainCount(const void* p) { return p ? static_cast<const PassObject*>(p)->refs.load() : 0; }
const void* gpuBufferContents(const void* b) { return b ? static_cast<const MTLBuffer*>(b)->contents : nullptr; }
size_t gpuBufferLength(const void* b) { return b ? static_cast<const MTLBuffer*>(b)->length : 0; }

void MTLDevice::openShaders(const std::string& path) {
    Host::Render::initializeShaders(path, ".index");
    auto& r = runtime();
    r.shaders.create(r.context, path);
    installText();
    r.white = newTextureWithDescriptor({VK_FORMAT_R8G8B8A8_UNORM, 1, 1});
    r.cube = newTextureWithDescriptor(
        MTLTextureDescriptor::textureCubeDescriptorWithPixelFormat(VK_FORMAT_R8G8B8A8_UNORM, 1, false));
    u32 white = ~0u, black = 0xff000000;
    r.white->replaceRegion({1, 1, 1}, 0, &white, 4);
    for (u32 i = 0; i < 6; i++) r.cube->replaceRegion({1, 1, 1}, 0, i, &black, 4, 4);
    r.zero = newBufferWithLength(65536, 0);
    memset(r.zero->contents, 0, r.zero->length);
    MTLSamplerDescriptor s;
    s.minFilter = s.magFilter = VK_FILTER_LINEAR;
    r.linear = newSamplerStateWithDescriptor(s);
}
id<MTLLibrary> MTLDevice::library(const std::string& name) {
    auto lib = makeObject<MTLLibrary>();
    lib->file = name;
    return lib;
}
id<MTLFunction> MTLLibrary::newFunctionWithName(const char* name, const MTLFunctionConstantValues& values, int*) {
    auto fn = makeObject<MTLFunction>();
    fn->name = name;
    std::string error;
    fn->entry = runtime().shaders.load(file, name, error);
    if (!fn->entry) fail(error);
    for (auto [key, value] : values.values) fn->constants.add(key, &value, sizeof(value));
    return fn;
}
id<MTLTexture> MTLDevice::newTextureWithDescriptor(const MTLTextureDescriptor& d) {
    auto& r = runtime();
    auto t = makeObject<MTLTexture>();
    static_cast<MTLTextureDescriptor&>(*t) = d;
    ImageDescription desc;
    desc.width = d.width;
    desc.height = d.height;
    desc.format = d.pixelFormat;
    desc.arrayLayers = d.arrayLength;
    desc.cube = d.textureType == MTLTextureTypeCube;
    desc.arrayView = d.textureType == MTLTextureType2DArray;
    desc.mipLevels = d.mipmapLevelCount;
    desc.swizzle = d.swizzle;
    // Expand luminance before sampling so alpha stays linear on sRGB textures.
    if (d.pixelFormat == VK_FORMAT_R8_SRGB || d.pixelFormat == VK_FORMAT_R8G8_SRGB) {
        desc.format = VK_FORMAT_R8G8B8A8_SRGB;
        desc.swizzle = {};
    }
    desc.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    if (d.usage & MTLTextureUsageShaderWrite) {
        // cs_restore_lens_dirt is the only storage image. glslang declares
        // RWTexture2D<float4> with the explicit Rgba32f image format.
        desc.format = VK_FORMAT_R32G32B32A32_SFLOAT;
        desc.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    }
    if (d.pixelFormat == VK_FORMAT_D32_SFLOAT || d.pixelFormat == VK_FORMAT_S8_UINT) {
        desc.format = r.depthFormat();
        desc.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    } else if (d.usage & MTLTextureUsageRenderTarget)
        desc.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (!r.allocator.createImage(desc, t->image))
        fail("cannot allocate texture " + std::to_string(d.width) + "x" + std::to_string(d.height) + " format " +
             std::to_string(desc.format));
    r.tracker.addImage(t->image.image, t->image.aspect, desc.mipLevels, desc.arrayLayers);
    ++r.counts.textureCreates;
    return t;
}
MTLTexture::~MTLTexture() {
    if (!image.allocation) return;
    auto& r = runtime();
    for (auto& [key, view] : slices) r.vk().vkDestroyImageView(r.context.device, view, nullptr);
    r.tracker.removeImage(image.image);
    r.allocator.destroyImage(image);
}
VkImageView MTLTexture::attachment(u32 layer, u32 level) {
    if (arrayLength == 1 && mipmapLevelCount == 1 && !textureType) return image.view;
    auto& view = slices[{layer, level}];
    if (!view) {
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.image = image.image;
        info.format = image.format;
        info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        info.subresourceRange = {image.aspect, level, 1, layer, 1};
        auto& r = runtime();
        if (r.vk().vkCreateImageView(r.context.device, &info, nullptr, &view) != VK_SUCCESS)
            fail("attachment view creation failed");
    }
    return view;
}
void MTLTexture::replaceRegion(MTLSize region, u32 level, u32 layer, const void* bytes, size_t stride, size_t) {
    if (!queued) {
        runtime().pendingUploads.push_back(id<MTLTexture>::borrow(this));
        queued = true;
    }
    const bool blocks = pixelFormat >= VK_FORMAT_BC1_RGB_UNORM_BLOCK && pixelFormat <= VK_FORMAT_BC7_SRGB_BLOCK;
    size_t rows = blocks ? (region.height + 3) / 4 : region.height;
    auto data = static_cast<const u8*>(bytes);
    if (pixelFormat == VK_FORMAT_R8_SRGB || pixelFormat == VK_FORMAT_R8G8_SRGB) {
        const size_t channels = pixelFormat == VK_FORMAT_R8_SRGB ? 1 : 2;
        std::vector<u8> rgba(region.width * rows * 4);
        for (size_t y = 0; y < rows; y++)
            for (size_t x = 0; x < region.width; x++) {
                auto* pixel = data + y * stride + x * channels;
                auto* dest = rgba.data() + 4 * (y * region.width + x);
                dest[0] = dest[1] = dest[2] = pixel[0];
                dest[3] = channels == 1 ? 255 : pixel[1];
            }
        uploads.push_back({level, layer, std::move(rgba)});
    } else
        uploads.push_back({level, layer, {data, data + stride * rows}});
}
// Spend the staging ring during loading frames, before a draw would need
// to interrupt rendering. Late textures still upload on demand in bind().
void Runtime::stageTextures() {
    auto& staging = frame->staging;
    // A byte budget alone allows thousands of tiny images and mip barriers
    // in one loading frame. Leave time for the loading movie and input.
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(3);
    while (!pendingUploads.empty() && staging.used() < staging.capacity() &&
           std::chrono::steady_clock::now() < deadline) {
        auto t = std::move(pendingUploads.front());
        pendingUploads.pop_front();
        t->queued = false;
        if (t->uploads.empty() || t.retainCount() == 1) continue;
        hold(t);
        t->upload();
        tracker.use(t->image.image, ImageUse::Sampled,
                    VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    }
    flush();
}
void MTLTexture::upload() {
    if (uploads.empty()) return;
    auto& r = runtime();
    r.pause();
    Uploader writer(r.context, r.allocator, r.tracker);
    for (auto& part : uploads)
        if (!writer.uploadImage(*r.frame, image, part.mip, part.layer, part.data.data(), part.data.size()))
            fail("texture upload failed");
    uploads.clear();
}
id<MTLBuffer> MTLDevice::newBufferWithLength(size_t size, int) {
    auto& r = runtime();
    auto b = makeObject<MTLBuffer>();
    BufferDescription desc;
    desc.size = std::max<size_t>(size, 4);
    desc.use = MemoryUse::Readback;
    desc.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT |
                 VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT |
                 VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (!r.allocator.createBuffer(desc, b->allocation)) fail("buffer allocation failed");
    b->contents = b->allocation.mapped;
    b->length = size;
    r.tracker.addBuffer(b->allocation.buffer);
    ++r.counts.bufferCreates;
    r.counts.bufferCreateBytes += size;
    return b;
}
id<MTLBuffer> MTLDevice::newBufferWithBytes(const void* data, size_t n, int options) {
    auto b = newBufferWithLength(n, options);
    if (n) memcpy(b->contents, data, n);
    return b;
}
MTLBuffer::~MTLBuffer() {
    if (!allocation.buffer) return;
    auto& r = runtime();
    r.tracker.removeBuffer(allocation.buffer);
    r.allocator.destroyBuffer(allocation);
}
id<MTLSamplerState> MTLDevice::newSamplerStateWithDescriptor(const MTLSamplerDescriptor& d) {
    SamplerDescription s;
    s.minFilter = d.minFilter;
    s.magFilter = d.magFilter;
    s.addressU = d.sAddressMode;
    s.addressV = d.tAddressMode;
    s.mipmapMode =
        d.mipFilter == MTLSamplerMipFilterLinear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
    if (d.mipFilter) s.maxLod = VK_LOD_CLAMP_NONE;
    s.maxAnisotropy = d.maxAnisotropy;
    if (d.compareFunction != VK_COMPARE_OP_NEVER) {
        s.compare = true;
        s.compareOp = d.compareFunction;
    }
    auto sampler = makeObject<MTLSamplerState>();
    sampler->handle = runtime().samplers.get(s);
    if (!sampler->handle) fail("sampler creation failed");
    return sampler;
}
id<MTLDepthStencilState> MTLDevice::newDepthStencilStateWithDescriptor(const MTLDepthStencilDescriptor& d) {
    auto state = makeObject<MTLDepthStencilState>();
    static_cast<MTLDepthStencilDescriptor&>(*state) = d;
    return state;
}
