#pragma once

// One benchmark run of ZOMBI's frames (--bench N with --front-end-play; tools/perf_bench.py,
// docs/performance_report.md): the frames before `warmup` are played but not measured; from there on
// the run takes the process's CPU time, instructions and cycles, the heap's allocations, the draw
// counters, the per-frame wall and CPU times, and prints it all as "ZD_BENCH ..." lines at the end.

#include <vector>

#include "App/bench_stats.h"
#include "Gear/Core/Types.h"

namespace Host::Render {
class Renderer;
}

namespace Host::App::Bench {

class Run {
public:
    Run(Host::Render::Renderer& renderer, u32 warmup, bool allocSites);

    // frame: the loop's 1-based frame number; the measuring starts at frame warmup + 1
    void beginFrame(u32 frame);

    // The frame's wall time in milliseconds (everything the loop did, the offscreen wait included)
    void endFrame(f64 wallMs);

    // The audio mixer's time for this frame's worth of samples (the audio thread's callback in the window)
    void audioRendered(f64 ms) { audioMs_ += ms; }

    // What the loop waited for the GPU (the window's nextDrawable)
    void gpuWait(f64 ms) { waitMs_ += ms; }

    // Waits for the GPU and prints the report; width and height: the frames' size
    void finish(u32 width, u32 height);

    bool measuring() const { return measuring_; }

private:
    Host::Render::Renderer& renderer_;
    u32 warmup_;
    bool allocSites_;
    bool measuring_ = false;
    u32 measured_ = 0;
    f64 audioMs_ = 0, waitMs_ = 0;
    ProcessStats created_, start_, afterWarmup_, lastTick_;
    std::vector<ThreadCpu> threadsStart_;
    f64 wallStart_ = 0;
    std::vector<f32> frameWallMs_, frameCpuMs_;
    f64 cpuAtFrameStart_ = 0;
};

}  // namespace Host::App::Bench
