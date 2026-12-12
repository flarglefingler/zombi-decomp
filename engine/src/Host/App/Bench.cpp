// Bench (the benchmark run): one measured run of ZOMBI's frames, printed as "ZD_BENCH ..." lines.
//
// Run is the loop's side of --bench N with --front-end-play (docs/performance_report.md): it skips the warmup frames,
// then per frame takes the wall and CPU times, every ZD_BENCH_TICK frames prints a trend line, and at the end
// prints the whole report (CPU time, instructions and cycles, memory, the heap's allocations, the draw counters, the
// stalls, the threads' CPU time, the allocation sites). tools/perf_bench.py reads those lines: their text is a
// contract. The process measurements it uses (ProcessStats, threadCpu, the allocation counters) are OS code, in
// Platform/MacOS/BenchStats.cpp, declared in Bench.h.
// Host-only: nothing here reaches the game's state or its output.
// Was: bench_run.cpp (bench_run.h and bench_stats.h are Bench.h).

#include "App/Bench.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>

#ifdef __APPLE__
#include <malloc/malloc.h>
#endif

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Perf.h"
#include "Render/Renderer.h"

namespace Host::App::Bench {

namespace {

// Units of the printed numbers
constexpr f64 kBytesPerKib = 1024.0;
constexpr f64 kBytesPerMib = 1024.0 * 1024.0;
constexpr f64 kMillisecondsPerSecond = 1000.0;
constexpr f64 kMillion = 1e6;
constexpr f64 kNanojoulesPerMicrojoule = 1000.0;

// A frame over this many milliseconds of wall time is a stall; over the second one, a long stall
constexpr f32 kStallMilliseconds = 50;
constexpr f32 kLongStallMilliseconds = 250;

// A thread's line is printed when it used more CPU than this over the run (in seconds)
constexpr f64 kThreadReportMinimumSeconds = 0.0005;

// The call-stack sites printed at the end: the most frequent ones
constexpr size_t kReportedSites = 40;

f64 nowSeconds() { return std::chrono::duration<f64>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

f64 cpuSeconds(const ProcessStats& stats) { return stats.userSeconds + stats.systemSeconds; }

// The mean, the median, the 95th and 99th percentile and the maximum of the frame times
struct Spread {
    f64 mean = 0;
    f64 median = 0;
    f64 p95 = 0;
    f64 p99 = 0;
    f64 max = 0;
};

Spread spread(std::vector<f32> values) {
    Spread result;
    if (values.empty()) return result;

    std::sort(values.begin(), values.end());

    f64 sum = 0;
    for (f32 value : values) sum += value;

    auto at = [&](f64 quantile) { return f64(values[size_t(f64(values.size() - 1) * quantile)]); };
    result.mean = sum / f64(values.size());
    result.median = at(0.5);
    result.p95 = at(0.95);
    result.p99 = at(0.99);
    result.max = f64(values.back());

    return result;
}

f64 mib(u64 bytes) { return f64(bytes) / kBytesPerMib; }

}  // namespace

Run::Run(Host::Render::Renderer& renderer, u32 warmup, bool allocSites)
    : renderer_(renderer), warmup_(warmup), allocSites_(allocSites), created_(processStats()) {
    Gear::perf::keepAll = false;
}

void Run::beginFrame(u32 frame) {
    if (!measuring_ && frame == warmup_ + 1) {
        measuring_ = true;
        renderer_.finishOffscreenFrames();

        // The counters wrap Metal's encoder calls, which costs a little on every one: only when asked for
        // (ZD_BENCH_COUNTERS=1; tools/perf_bench.py's "counts" run), so the timing runs are without
        if (Gear::switchGet("ZD_BENCH_COUNTERS")) {
            renderer_.enableDrawCounters();
            renderer_.resetDrawCounters();
        }

        renderer_.resetGpuProfile();
        renderer_.resetOffscreenGpu();
        startAllocCounting(allocSites_);
        Gear::perf::all.clear();
        Gear::perf::keepAll = true;
        start_ = afterWarmup_ = lastTick_ = processStats();
        threadsStart_ = threadCpu();
        wallStart_ = nowSeconds();
        audioMs_ = waitMs_ = 0;
    }

    if (measuring_) cpuAtFrameStart_ = cpuSeconds(processStats());
}

void Run::endFrame(f64 wallMs) {
    if (!measuring_) return;

    frameWallMs_.push_back(f32(wallMs));
    const ProcessStats now = processStats();
    frameCpuMs_.push_back(f32((cpuSeconds(now) - cpuAtFrameStart_) * kMillisecondsPerSecond));
    measured_++;

    // A line every ZD_BENCH_TICK frames (default 0: none): the run's trend, for soak runs (a leak shows as
    // growth, a build-up of work as the instructions per frame going up)
    static const u32 tick = Gear::switchGet("ZD_BENCH_TICK") ? u32(std::atoi(Gear::switchGet("ZD_BENCH_TICK"))) : 0;
    if (tick && measured_ % tick == 0) {
        const f64 frames = f64(tick);

        // (cycles over CPU seconds is the clock the process ran at: a fanless machine under sustained load shows it
        // falling)
        const f64 cpuMs = (cpuSeconds(now) - cpuSeconds(lastTick_)) * kMillisecondsPerSecond;
        const Host::Render::Renderer::ResourceStats resources = renderer_.resourceStats();

        // The malloc zones' live bytes and what they have taken from the system (a loop of level loads that is flat
        // in the first and rising in the second is the allocator's fragmentation, not a leak)
#ifdef __APPLE__
        malloc_statistics_t heap{};
        malloc_zone_statistics(nullptr, &heap);
#else
        // Windows and Linux have no malloc zones: the three heap numbers read 0 (Platform/Windows|Linux/BenchStats.cpp)
        struct {
            u64 size_in_use = 0, size_allocated = 0;
            u32 blocks_in_use = 0;
        } heap;
#endif

        std::printf(
            "ZD_BENCH_TICK frame=%u footprint_mib=%.1f resident_mib=%.1f instr_m_per_frame=%.2f cpu_ms_per_frame=%.3f "
            "cycles_m_per_frame=%.2f ghz=%.2f gpu_device_mib=%.1f textures_n=%llu meshes_n=%llu "
            "malloc_in_use_mib=%.1f malloc_blocks=%u malloc_allocated_mib=%.1f\n",
            measured_, mib(now.footprintBytes), mib(now.residentBytes),
            f64(now.instructions - lastTick_.instructions) / frames / kMillion, cpuMs / frames,
            f64(now.cycles - lastTick_.cycles) / frames / kMillion,
            cpuMs > 0 ? f64(now.cycles - lastTick_.cycles) / (cpuMs * kMillion) : 0.0,
            mib(resources.deviceAllocatedBytes), static_cast<unsigned long long>(resources.textureCount),
            static_cast<unsigned long long>(resources.meshCount), f64(heap.size_in_use) / kBytesPerMib,
            heap.blocks_in_use, f64(heap.size_allocated) / kBytesPerMib);
        lastTick_ = now;
        std::fflush(stdout);
    }
}

void Run::finish(u32 width, u32 height) {
    renderer_.finishOffscreenFrames();
    if (!measuring_ || measured_ == 0) {
        std::printf("ZD_BENCH error=no frames measured (the script is shorter than the warmup)\n");
        return;
    }

    const f64 frames = f64(measured_);
    const f64 wall = nowSeconds() - wallStart_;
    const ProcessStats end = processStats();
    const AllocCounts alloc = allocCounts();
    const Host::Render::Renderer::DrawCounters draws = renderer_.drawCounters();
    const Host::Render::Renderer::ResourceStats resources = renderer_.resourceStats();

    std::printf("ZD_BENCH frames=%u size=%ux%u wall_s=%.3f\n", measured_, width, height, wall);

    // What the start-up cost before the first frame: the archives' index, the level's load, the renderer's set-up
    std::printf(
        "ZD_BENCH startup seconds=%.3f cpu_s=%.3f instructions_m=%.0f footprint_mib=%.1f peak_footprint_mib=%.1f\n",
        created_.ageSeconds, cpuSeconds(created_), f64(created_.instructions) / kMillion, mib(created_.footprintBytes),
        mib(created_.peakFootprintBytes));
    std::printf("ZD_BENCH cpu user_s=%.4f sys_s=%.4f total_ms_per_frame=%.4f instructions_per_frame=%.0f "
                "cycles_per_frame=%.0f energy_uj_per_frame=%.1f\n",
                end.userSeconds - start_.userSeconds, end.systemSeconds - start_.systemSeconds,
                (cpuSeconds(end) - cpuSeconds(start_)) * kMillisecondsPerSecond / frames,
                f64(end.instructions - start_.instructions) / frames, f64(end.cycles - start_.cycles) / frames,
                f64(end.energyNanojoules - start_.energyNanojoules) / frames / kNanojoulesPerMicrojoule);

    auto printSpread = [](const char* key, const Spread& values) {
        std::printf("ZD_BENCH %s mean=%.4f median=%.4f p95=%.4f p99=%.4f max=%.4f\n", key, values.mean, values.median,
                    values.p95, values.p99, values.max);
    };

    printSpread("frame_wall_ms", spread(frameWallMs_));
    printSpread("frame_cpu_ms", spread(frameCpuMs_));

    u32 stallsOver50ms = 0;
    u32 stallsOver250ms = 0;
    f64 stallMs = 0;

    for (f32 frameMs : frameWallMs_) {
        if (frameMs > kStallMilliseconds) {
            stallsOver50ms++;
            stallMs += frameMs;
        }

        if (frameMs > kLongStallMilliseconds) stallsOver250ms++;
    }

    std::printf("ZD_BENCH stalls over50ms=%u over250ms=%u stall_total_ms=%.1f\n", stallsOver50ms, stallsOver250ms,
                stallMs);
    std::printf("ZD_BENCH audio_mixer_ms_per_frame=%.4f gpu_wait_ms_per_frame=%.4f gpu_ms_per_frame=%.4f\n",
                audioMs_ / frames, waitMs_ / frames, renderer_.offscreenGpuMs());
    std::printf("ZD_BENCH memory_mib footprint_start=%.1f footprint_end=%.1f resident_end=%.1f peak_footprint=%.1f "
                "peak_resident=%.1f compressed=%.1f\n",
                mib(start_.footprintBytes), mib(end.footprintBytes), mib(end.residentBytes),
                mib(end.peakFootprintBytes), mib(end.peakResidentBytes), mib(end.compressedBytes));
    std::printf(
        "ZD_BENCH alloc_per_frame allocs=%.1f frees=%.1f reallocs=%.1f kib=%.1f main_allocs=%.1f main_frees=%.1f "
        "main_kib=%.1f\n",
        f64(alloc.allocs) / frames, f64(alloc.frees) / frames, f64(alloc.reallocs) / frames,
        f64(alloc.bytes) / frames / kBytesPerKib, f64(alloc.mainAllocs) / frames, f64(alloc.mainFrees) / frames,
        f64(alloc.mainBytes) / frames / kBytesPerKib);
    std::printf("ZD_BENCH draws_per_frame render_passes=%.2f compute_passes=%.2f blit_passes=%.2f draws=%.1f "
                "triangles=%.0f dispatches=%.1f pipeline_sets=%.1f depth_stencil_sets=%.1f texture_binds=%.1f "
                "buffer_binds=%.1f bytes_binds=%.1f sampler_binds=%.1f\n",
                f64(draws.renderPasses) / frames, f64(draws.computePasses) / frames, f64(draws.blitPasses) / frames,
                f64(draws.draws) / frames, f64(draws.triangles) / frames, f64(draws.dispatches) / frames,
                f64(draws.pipelineStates) / frames, f64(draws.depthStencilStates) / frames,
                f64(draws.textureBinds) / frames, f64(draws.bufferBinds) / frames, f64(draws.bytesBinds) / frames,
                f64(draws.samplerBinds) / frames);

    std::printf(
        "ZD_BENCH redundant_per_frame pipeline_sets=%.1f depth_stencil_sets=%.1f texture_binds=%.1f buffer_binds=%.1f\n",
        f64(draws.pipelineRedundant) / frames, f64(draws.depthStencilRedundant) / frames,
        f64(draws.textureRedundant) / frames, f64(draws.bufferRedundant) / frames);
    std::printf("ZD_BENCH creates_per_frame buffers=%.2f buffer_kib=%.1f textures=%.3f\n",
                f64(draws.bufferCreates) / frames, f64(draws.bufferCreateBytes) / frames / kBytesPerKib,
                f64(draws.textureCreates) / frames);
    std::printf("ZD_BENCH gpu_mib device_allocated=%.1f working_set_limit=%.1f game_textures=%.1f game_textures_n=%llu "
                "meshes=%.1f meshes_n=%llu targets=%.1f materials_n=%llu skinned_meshes_n=%llu\n",
                mib(resources.deviceAllocatedBytes), mib(resources.deviceWorkingSetBytes), mib(resources.textureBytes),
                static_cast<unsigned long long>(resources.textureCount), mib(resources.meshBytes),
                static_cast<unsigned long long>(resources.meshCount), mib(resources.targetBytes),
                static_cast<unsigned long long>(resources.materialCount),
                static_cast<unsigned long long>(resources.skinnedMeshCount));
    for (const auto& [name, bytes] : resources.targets) {
        std::printf("ZD_BENCH target %s mib=%.2f\n", name.c_str(), mib(bytes));
    }

    // The threads' CPU time over the run, by name
    std::map<std::string, f64> before, after;
    for (const ThreadCpu& thread : threadsStart_) before[thread.name] += thread.seconds;
    for (const ThreadCpu& thread : threadCpu()) after[thread.name] += thread.seconds;
    for (const auto& [name, seconds] : after) {
        const f64 delta = seconds - before[name];
        if (delta > kThreadReportMinimumSeconds) {
            std::printf("ZD_BENCH thread %s cpu_ms_per_frame=%.4f\n", name.c_str(),
                        delta * kMillisecondsPerSecond / frames);
        }
    }

    Gear::perf::summary(stdout);
    if (Gear::switchGet("ZD_BENCH_LARGE")) {
        for (const std::string& site : largeSites(kReportedSites)) std::printf("ZD_BENCH large %s\n", site.c_str());
    }

    if (allocSites_) {
        for (const std::string& site : allocSites(kReportedSites)) std::printf("ZD_BENCH site %s\n", site.c_str());
    }

    std::fflush(stdout);
}

}  // namespace Host::App::Bench
