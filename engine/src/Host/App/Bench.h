#pragma once

// Bench (header): the benchmark of ZOMBI's frames (--bench N with --front-end-play; tools/perf_bench.py,
// docs/performance_report.md). Two parts, both in Host::App::Bench:
//   ProcessStats, ThreadCpu, AllocCounts and their functions: the OS measurements (CPU time, instructions and
//       cycles, memory, per-thread CPU time, the heap's allocation counts), declared here and written per OS:
//       Platform/MacOS/BenchStats.cpp (mach, libproc, libmalloc's malloc_logger);
//   Run: one measured run of the frames, which prints the "ZD_BENCH ..." lines (App/Bench.cpp).
// Host-only: nothing here reaches the game's state or its output.
// Was: bench_stats.h (the measurements), bench_run.h (Run).

#include <string>
#include <vector>

#include "Gear/Types.h"

namespace Host::App::Bench {

// Process measurements for the benchmark runs (tools/perf_bench.py, docs/performance_report.md):
// CPU time, retired instructions and cycles, resident memory, per-thread CPU time and the heap's
// allocation counts. Host-only: nothing here reaches the game's state or its output.
//
// CPU time, instructions and cycles are what a loaded or throttled machine leaves comparable
// (wall-clock frame times are not), so the benchmark reports those first.
struct ProcessStats {
    f64 userSeconds = 0;               // getrusage(RUSAGE_SELF): the user time, every thread
    f64 systemSeconds = 0;             // getrusage: the system time
    u64 instructions = 0;              // proc_pid_rusage ri_instructions (0 if unavailable)
    u64 cycles = 0;                    // proc_pid_rusage ri_cycles (0 if unavailable)
    u64 energyNanojoules = 0;          // ri_energy_nj: the kernel's CPU energy estimate for the process
    u64 residentBytes = 0;             // TASK_VM_INFO resident_size
    u64 footprintBytes = 0;            // phys_footprint: the number Activity Monitor calls Memory
    u64 peakFootprintBytes = 0;        // ri_lifetime_max_phys_footprint
    u64 peakResidentBytes = 0;         // ru_maxrss
    u64 compressedBytes = 0;           // memory the VM compressor holds for the process
    f64 ageSeconds = 0;                // since the process started (ri_proc_start_abstime)
};

ProcessStats processStats();

struct ThreadCpu {
    std::string name;
    f64 seconds = 0;  // user + system
};

// Every live thread's CPU time (threads that have exited are only in the process total)
std::vector<ThreadCpu> threadCpu();

// The heap's counts since the last reset, read through libmalloc's malloc_logger hook. The main
// thread's are kept apart; the hook costs a few ns an allocation, so it is on only when asked for
// (startAllocCounting). With sites on, the main thread's allocations are also grouped by call
// stack, for allocSites.
struct AllocCounts {
    u64 allocs = 0;
    u64 frees = 0;
    u64 reallocs = 0;
    u64 bytes = 0;
    u64 mainAllocs = 0;
    u64 mainFrees = 0;
    u64 mainBytes = 0;
};

void startAllocCounting(bool sites);
void resetAllocCounts();
AllocCounts allocCounts();

// The `count` call stacks the main thread allocated from most since the reset, as text lines
// "<allocations> <bytes> <frame> < <frame> < ..." (symbolised as far as the executable's symbols go)
std::vector<std::string> allocSites(size_t count);

// Where the memory that stays comes from: from the call to startLargeTracking, every allocation of
// 64 KiB or more is remembered with its call stack until it is freed. largeSites gives the stacks
// holding the most bytes now, as "<live bytes> <live blocks> <frame> < <frame> ...". (The textures'
// pixels, the meshes' vertices, the sound waves; the many small blocks are not followed.)
void startLargeTracking();
std::vector<std::string> largeSites(size_t count);

}  // namespace Host::App::Bench

// One benchmark run of ZOMBI's frames (--bench N with --front-end-play; tools/perf_bench.py,
// docs/performance_report.md): the frames before `warmup` are played but not measured; from there on
// the run takes the process's CPU time, instructions and cycles, the heap's allocations, the draw
// counters, the per-frame wall and CPU times, and prints it all as "ZD_BENCH ..." lines at the end.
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
    f64 audioMs_ = 0;
    f64 waitMs_ = 0;
    ProcessStats created_;
    ProcessStats start_;
    ProcessStats afterWarmup_;
    ProcessStats lastTick_;
    std::vector<ThreadCpu> threadsStart_;
    f64 wallStart_ = 0;
    std::vector<f32> frameWallMs_;
    std::vector<f32> frameCpuMs_;
    f64 cpuAtFrameStart_ = 0;
};

}  // namespace Host::App::Bench
