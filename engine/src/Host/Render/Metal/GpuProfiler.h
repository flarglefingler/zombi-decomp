#pragma once

// Per-pass GPU timing for the renderer (ZD_PROFILE=1). Every pass gets timestamps at its
// stage boundaries; when a frame's command buffer completes they're resolved and averaged
// per pass label, and a table is logged every few seconds (and at exit).
//
// Implemented in GpuProfiler.mm; the renderer owns one when the GPU can sample counters (create() says) and calls
// beginFrame / attach / endFrame around each frame's passes.

#include "Render/MetalForPlainCpp.h"

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "Gear/Types.h"

namespace Host::Render {

class GpuProfiler {
public:
    // nil-safe: returns nullptr when the GPU can't sample at stage boundaries.
    static std::unique_ptr<GpuProfiler> create(id<MTLDevice> device);
    GpuProfiler(id<MTLDevice> device, id<MTLCounterSet> timestamps);
    ~GpuProfiler();

    void beginFrame();
    void attach(MTLRenderPassDescriptor* pass, const char* label);
    MTLComputePassDescriptor* computePass(const char* label);
    MTLBlitPassDescriptor* blitPass(const char* label);
    void endFrame(id<MTLCommandBuffer> commandBuffer, f64 cpuMs);

    // Forgets the frames so far (the benchmark runs measure after their warm-up: Host/App/Bench.h)
    void reset();

private:
    struct Slot {
        id<MTLCounterSampleBuffer> buffer;
        std::vector<std::string> labels;
    };

    bool take(const char* label, u32& index);
    void report();

    static constexpr u32 kSlots = 3;       // frames in flight whose timestamps are kept apart
    static constexpr u32 kMaxPasses = 128;  // passes one frame can time (a start and an end sample each)
    Slot slots_[kSlots];
    u32 current_ = 0;
    std::mutex mutex_;
    std::map<std::string, std::pair<f64, u32>> passes_;  // label -> total ms, samples
    f64 frameGpuMs_ = 0;
    f64 frameCpuMs_ = 0;
    u32 frames_ = 0;
    u32 framesSinceReport_ = 0;
    u64 lastEnd_ = 0;  // the latest pass end so far, in any frame (frames overlap on the GPU)
};

}  // namespace Host::Render
