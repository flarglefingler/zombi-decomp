#pragma once
#include "Render/MetalForPlainCpp.h"
#include "Render/Vulkan/Frame/Frames.h"
#include "Render/Vulkan/Pipeline/PipelineBuilder.h"
#include "Render/Vulkan/Pipeline/DynamicState.h"
#include <atomic>
#include <array>
#include <memory>
#include <mutex>
#include <string>

namespace vkpass = Host::Render::Vulkan;
constexpr bool YES = true, NO = false;
struct PassObject {
    std::atomic<long> refs{1};
    virtual ~PassObject() = default;
};
template <class T>
id<T> makeObject() {
    return id<T>::adopt(new T());
}
template <class T>
void* owned(id<T> object) {
    gpuObjectRetain(object.raw());
    return object.raw();
}
struct MTLViewport {
    double x, y, width, height, znear, zfar;
};
struct MTLSize {
    size_t width, height, depth;
};
inline MTLSize MTLSizeMake(size_t x, size_t y, size_t z) { return {x, y, z}; }
inline MTLSize MTLRegionMake2D(int, int, size_t w, size_t h) { return {w, h, 1}; }
inline VkOffset3D MTLOriginMake(int x, int y, int z) { return {x, y, z}; }
inline VkClearColorValue MTLClearColorMake(double r, double g, double b, double a) {
    return {{float(r), float(g), float(b), float(a)}};
}
inline VkComponentMapping MTLTextureSwizzleChannelsMake(VkComponentSwizzle r, VkComponentSwizzle g,
                                                        VkComponentSwizzle b, VkComponentSwizzle a) {
    return {r, g, b, a};
}
inline size_t NSMakeRange(int, size_t n) { return n; }

struct MTLTextureDescriptor {
    VkFormat pixelFormat{};
    u32 width = 1, height = 1, mipmapLevelCount = 1, arrayLength = 1;
    int storageMode = 0, textureType = 0, usage = 1;
    VkComponentMapping swizzle{};
    static MTLTextureDescriptor texture2DDescriptorWithPixelFormat(VkFormat format, u32 w, u32 h, bool) {
        return {format, w, h};
    }
    static MTLTextureDescriptor textureCubeDescriptorWithPixelFormat(VkFormat format, u32 size, bool) {
        MTLTextureDescriptor d{format, size, size};
        d.textureType = MTLTextureTypeCube;
        d.arrayLength = 6;
        return d;
    }
};
struct MTLTexture : PassObject, MTLTextureDescriptor {
    vkpass::Image image;
    struct Upload {
        u32 mip, layer;
        std::vector<u8> data;
    };
    std::vector<Upload> uploads;
    id<MTLTexture> snapshot;
    bool queued = false;
    void upload();
    std::map<std::pair<u32, u32>, VkImageView> slices;
    VkImageView attachment(u32 layer, u32 level);
    void replaceRegion(MTLSize, u32, u32, const void*, size_t, size_t);
    void replaceRegion(MTLSize region, u32 mip, const void* src, size_t stride) {
        replaceRegion(region, mip, 0, src, stride, 0);
    }
    ~MTLTexture();
};
struct MTLBuffer : PassObject {
    vkpass::Buffer allocation;
    void* contents = nullptr;
    size_t length = 0;
    ~MTLBuffer();
};
struct MTLSamplerDescriptor {
    VkFilter minFilter{}, magFilter{};
    int mipFilter = 0, borderColor = 0;
    VkSamplerAddressMode sAddressMode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, tAddressMode = sAddressMode;
    int maxAnisotropy = 1;
    VkCompareOp compareFunction = VK_COMPARE_OP_NEVER;
};
struct MTLSamplerState : PassObject {
    VkSampler handle{};
};
struct MTLStencilDescriptor {
    VkCompareOp stencilCompareFunction = VK_COMPARE_OP_ALWAYS;
    VkStencilOp stencilFailureOperation{}, depthFailureOperation{}, depthStencilPassOperation{};
    u32 readMask = 255, writeMask = 255;
};
struct MTLDepthStencilDescriptor {
    VkCompareOp depthCompareFunction = VK_COMPARE_OP_ALWAYS;
    bool depthWriteEnabled = false;
    MTLStencilDescriptor frontFaceStencil, backFaceStencil;
};
struct MTLDepthStencilState : PassObject, MTLDepthStencilDescriptor {};
struct MTLVertexDescriptor {
    struct Attribute {
        VkFormat format{};
        u32 offset = 0, bufferIndex = 0;
    } attributes[32];
    struct Layout {
        u32 stride = 0;
    } layouts[32];
    MTLVertexDescriptor(std::nullptr_t = nullptr) {}
};
struct MTLFunctionConstantValues {
    std::map<u32, u32> values;
    void setConstantValue(const bool* value, int, u32 key) { values[key] = *value; }
};
struct MTLFunction : PassObject {
    std::string name;
    const vkpass::ShaderEntry* entry = nullptr;
    vkpass::SpecializationData constants;
};
struct MTLLibrary : PassObject {
    std::string file;
    id<MTLFunction> newFunctionWithName(const char*, const MTLFunctionConstantValues& = {}, int* = nullptr);
};
struct MTLRenderPipelineDescriptor {
    id<MTLFunction> vertexFunction, fragmentFunction;
    MTLVertexDescriptor vertexDescriptor;
    VkFormat depthAttachmentPixelFormat{}, stencilAttachmentPixelFormat{};
    struct Color {
        VkFormat pixelFormat{};
        bool blendingEnabled = false;
        VkBlendFactor sourceRGBBlendFactor = VK_BLEND_FACTOR_ONE, destinationRGBBlendFactor{},
                      sourceAlphaBlendFactor = VK_BLEND_FACTOR_ONE, destinationAlphaBlendFactor{};
        VkBlendOp rgbBlendOperation{}, alphaBlendOperation{};
        u32 writeMask = 15;
    } colorAttachments[8];
};
struct MTLRenderPassDescriptor {
    struct Attachment {
        id<MTLTexture> texture;
        VkAttachmentLoadOp loadAction = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        VkAttachmentStoreOp storeAction{};
        VkClearColorValue clearColor{};
        double clearDepth = 1;
        u32 clearStencil = 0, slice = 0, level = 0;
    } colorAttachments[8], depthAttachment, stencilAttachment;
    MTLRenderPassDescriptor(std::nullptr_t = nullptr) {}
};
struct MTLRenderPipelineState : PassObject, MTLRenderPipelineDescriptor {
    const vkpass::PipelineLayout* layout = nullptr;
    using Key = std::array<u32, 12>; // topology, wireframe, depth, stencil and eight colour formats
    std::mutex variantMutex;
    std::map<Key, VkPipeline> variants;
    ~MTLRenderPipelineState();
};
struct MTLComputePipelineState : PassObject {
    id<MTLFunction> function;
    VkPipeline pipeline{};
    const vkpass::PipelineLayout* layout = nullptr;
    ~MTLComputePipelineState();
};
struct PassBindings {
    struct Slot {
        id<MTLBuffer> buffer;
        size_t offset = 0;
        vkpass::ConstantBlock constant;
    };
    Slot buffers[64];
    id<MTLTexture> textures[64];
    id<MTLSamplerState> samplers[64];
    void setBuffer(id<MTLBuffer> b, size_t off, u32 i) { buffers[i] = {b, off, {}}; }
    void setBytes(const void*, size_t, u32);
    void setTexture(id<MTLTexture> t, u32 i) { textures[i] = t; }
    void setSamplerState(id<MTLSamplerState> s, u32 i) { samplers[i] = s; }
};
struct MTLRenderCommandEncoder : PassObject {
    MTLRenderPassDescriptor pass;
    id<MTLRenderPipelineState> pipeline;
    PassBindings vertex, fragment;
    vkpass::DynamicState state, applied;
    VkPipeline bound{};
    VkBuffer boundBuffers[32]{};
    VkDeviceSize boundOffsets[32]{};
    bool started = false, rendering = false, lines = false;
    void setRenderPipelineState(id<MTLRenderPipelineState> p) { pipeline = p; }
    void setDepthStencilState(id<MTLDepthStencilState>);
    void setViewport(MTLViewport);
    void setScissorRect(MTLScissorRect);
    void setCullMode(VkCullModeFlags mode) { state.cullMode = mode; }
    void setDepthBias(float b, float s, float c) {
        state.depthBias = b || s;
        state.depthBiasConstant = b;
        state.depthBiasSlope = s;
        state.depthBiasClamp = c;
    }
    void setStencilReferenceValue(u32 r) { state.front.reference = state.back.reference = r; }
    void setBlendColorRed(float r, float g, float b, float a) {
        auto& v = state.blendConstants;
        v[0] = r;
        v[1] = g;
        v[2] = b;
        v[3] = a;
    }
    void setTriangleFillMode(int mode) { lines = mode == MTLTriangleFillModeLines; }
    void setVertexBuffer(id<MTLBuffer> b, size_t off, u32 i) { vertex.setBuffer(b, off, i); }
    void setVertexBufferOffset(size_t off, u32 i) { vertex.buffers[i].offset = off; }
    void setVertexBytes(const void* p, size_t n, u32 i) { vertex.setBytes(p, n, i); }
    void setFragmentBuffer(id<MTLBuffer> b, size_t off, u32 i) { fragment.setBuffer(b, off, i); }
    void setFragmentBytes(const void* p, size_t n, u32 i) { fragment.setBytes(p, n, i); }
    void setFragmentTexture(id<MTLTexture> t, u32 i) { fragment.setTexture(t, i); }
    void setFragmentSamplerState(id<MTLSamplerState> s, u32 i) { fragment.setSamplerState(s, i); }
    void drawPrimitives(VkPrimitiveTopology, u32, u32, u32 = 1);
    void drawIndexedPrimitives(VkPrimitiveTopology, u32, VkIndexType, id<MTLBuffer>, size_t, u32 = 1, int = 0, u32 = 0);
    void begin();
    void prepare(VkPrimitiveTopology);
    void endEncoding();
};
struct MTLComputeCommandEncoder : PassObject, PassBindings {
    id<MTLComputePipelineState> pipeline;
    void setComputePipelineState(id<MTLComputePipelineState> p) { pipeline = p; }
    void dispatchThreads(MTLSize, MTLSize);
    void dispatchThreadgroups(MTLSize, MTLSize);
    void endEncoding() {}
};
struct MTLBlitCommandEncoder : PassObject {
    void copyFromTexture(id<MTLTexture>, id<MTLTexture>);
    void copyFromTexture(id<MTLTexture>, u32, u32, VkOffset3D, MTLSize, id<MTLBuffer>, size_t, size_t, size_t);
    void fillBuffer(id<MTLBuffer>, size_t, u32);
    void generateMipmapsForTexture(id<MTLTexture>);
    void endEncoding() {}
};
struct MTLCommandBuffer : PassObject {
    bool nested = false;
    vkpass::Frame* frame = nullptr;
    id<MTLRenderCommandEncoder> renderCommandEncoderWithDescriptor(const MTLRenderPassDescriptor&);
    id<MTLComputeCommandEncoder> computeCommandEncoder() { return makeObject<MTLComputeCommandEncoder>(); }
    id<MTLBlitCommandEncoder> blitCommandEncoder() { return makeObject<MTLBlitCommandEncoder>(); }
    void addCompletedHandler(std::function<void()>);
    void commit();
    void waitUntilCompleted();
};
struct MTLCommandQueue : PassObject {
    id<MTLCommandBuffer> commandBuffer();
};
struct MTLDevice : PassObject {
    void openShaders(const std::string&);
    id<MTLLibrary> library(const std::string&);
    id<MTLCommandQueue> newCommandQueue() { return makeObject<MTLCommandQueue>(); }
    id<MTLTexture> newTextureWithDescriptor(const MTLTextureDescriptor&);
    id<MTLBuffer> newBufferWithLength(size_t, int);
    id<MTLBuffer> newBufferWithBytes(const void*, size_t, int);
    id<MTLSamplerState> newSamplerStateWithDescriptor(const MTLSamplerDescriptor&);
    id<MTLRenderPipelineState> newRenderPipelineStateWithDescriptor(const MTLRenderPipelineDescriptor&, int*);
    id<MTLComputePipelineState> newComputePipelineStateWithFunction(id<MTLFunction>, int*);
    id<MTLDepthStencilState> newDepthStencilStateWithDescriptor(const MTLDepthStencilDescriptor&);
};
bool savePixels(const std::string&, void*, u32, u32, bool);
