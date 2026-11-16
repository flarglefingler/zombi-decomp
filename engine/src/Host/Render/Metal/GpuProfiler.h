#pragma once

// Per-pass GPU timing for the renderer (ZD_PROFILE=1). Every pass gets timestamps at its
// stage boundaries; when a frame's command buffer completes they're resolved and averaged
// per pass label, and a table is logged every few seconds (and at exit).

#import <Metal/Metal.h>

#include <map>
#include <mutex>
#include <string>
#include <vector>

#include "Gear/Core/Types.h"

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
    void endFrame(id<MTLCommandBuffer> cb, f64 cpuMs);

    // Forgets the frames so far (the benchmark runs measure after their warm-up: Host/App/bench_run.h)
    void reset();

private:
    struct Slot {
        id<MTLCounterSampleBuffer> buffer;
        std::vector<std::string> labels;
    };

    bool take(const char* label, u32& index);
    void report();

    static constexpr u32 kSlots = 3, kMaxPasses = 128;
    Slot slots_[kSlots];
    u32 current_ = 0;
    std::mutex mutex_;
    std::map<std::string, std::pair<f64, u32>> passes_;  // label -> total ms, samples
    f64 frameGpuMs_ = 0, frameCpuMs_ = 0;
    u32 frames_ = 0, framesSinceReport_ = 0;
    u64 lastEnd_ = 0;  // the latest pass end so far, in any frame (frames overlap on the GPU)
};

}  // namespace Host::Render
