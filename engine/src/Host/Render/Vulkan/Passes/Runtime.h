#pragma once
#include "Render/Renderer.h"
#include "Render/Vulkan/Passes/Commands.h"
#include "Render/Vulkan/Frame/Uploader.h"
#include "Render/Vulkan/Swapchain.h"
#include "Render/Vulkan/Pipeline/PipelineCache.h"
#include "Gear/Logging/Log.h"
#include <unordered_set>
#include <condition_variable>
#include <thread>

namespace Host::Render::Vulkan {
struct Runtime {
    Context context;
    Allocator allocator;
    Frames frames;
    StateTracker tracker;
    ShaderLibrary shaders;
    PipelineLayouts layouts;
    SamplerCache samplers;
    Swapchain chain;
    PipelineCache cache;
    VkQueryPool times{};
    double gpuTotal = 0;
    u64 gpuCount = 0;
    void readTimes(u32 index);
    bool measured[kFramesInFlight]{};

    Frame* frame = nullptr;
    MTLRenderCommandEncoder* active = nullptr;
    id<MTLDevice> device;
    id<MTLTexture> white, cube;
    id<MTLBuffer> zero;
    id<MTLSamplerState> linear;
    Renderer::DrawCounters counts;
    std::unordered_set<void*> used;
    DescriptorWriter writer{VK_NULL_HANDLE};
    std::vector<u32> offsets;
    std::deque<id<MTLTexture>> pendingUploads;
    void stageTextures();
    std::mutex warmMutex;
    std::condition_variable warmReady;
    std::deque<id<MTLRenderPipelineState>> pendingPipelines;
    std::thread compiler;
    bool stopping = false;
    void prewarm(const id<MTLRenderPipelineState>& pipeline);
    void stopCompiler();
    ~Runtime() { stopCompiler(); }
    VkFormat depthFormat() const {
        return context.report.depthStencil32 ? VK_FORMAT_D32_SFLOAT_S8_UINT : VK_FORMAT_D24_UNORM_S8_UINT;
    }
    void pause();
    void flush();
    void start();
    void submit(bool present = false, u32 index = 0);
    void shutdown();
    VkCommandBuffer cmd() const { return frame->commands; }
    FunctionTable& vk() { return context.functions; }
    template <class T>
    void hold(const id<T>& object) {
        if (object && used.insert(object.raw()).second) frame->retire([object] {});
    }
};
Runtime& runtime();
void installText();
[[noreturn]] inline void fail(const std::string& error) { throw Gear::LoadError("Vulkan: " + error); }
}  // namespace Host::Render::Vulkan
