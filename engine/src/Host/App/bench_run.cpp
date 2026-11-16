#include "App/bench_run.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>

#include <malloc/malloc.h>

#include "Gear/Core/Perf.h"
#include "Render/Renderer.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::App::Bench {

namespace {

f64 nowSeconds() { return std::chrono::duration<f64>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

f64 cpuSeconds(const ProcessStats& s) { return s.userSeconds + s.systemSeconds; }

struct Spread {
    f64 mean = 0, median = 0, p95 = 0, p99 = 0, max = 0;
};

Spread spread(std::vector<f32> v) {
    Spread s;
    if (v.empty()) return s;
    std::sort(v.begin(), v.end());
    f64 sum = 0;
    for (f32 x : v) sum += x;
    auto at = [&](f64 q) { return f64(v[size_t(f64(v.size() - 1) * q)]); };
    s.mean = sum / f64(v.size());
    s.median = at(0.5);
    s.p95 = at(0.95);
    s.p99 = at(0.99);
    s.max = f64(v.back());

    return s;
}

f64 mib(u64 bytes) { return f64(bytes) / (1024.0 * 1024.0); }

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
    frameCpuMs_.push_back(f32((cpuSeconds(now) - cpuAtFrameStart_) * 1000.0));
    measured_++;

    // A line every ZD_BENCH_TICK frames (default 0: none): the run's trend, for soak runs (a leak shows as
    // growth, a build-up of work as the instructions per frame going up)
    static const u32 tick = Gear::switchGet("ZD_BENCH_TICK") ? u32(std::atoi(Gear::switchGet("ZD_BENCH_TICK"))) : 0;
    if (tick && measured_ % tick == 0) {
        const f64 frames = f64(tick);

        // (cycles over CPU seconds is the clock the process ran at: a fanless machine under sustained load shows it falling)
        const f64 cpuMs = (cpuSeconds(now) - cpuSeconds(lastTick_)) * 1000.0;
        const Host::Render::Renderer::ResourceStats res = renderer_.resourceStats();

        // The malloc zones' live bytes and what they have taken from the system (a loop of level loads that is flat
        // in the first and rising in the second is the allocator's fragmentation, not a leak)
        malloc_statistics_t heap{};
        malloc_zone_statistics(nullptr, &heap);
        std::printf(
            "ZD_BENCH_TICK frame=%u footprint_mib=%.1f resident_mib=%.1f instr_m_per_frame=%.2f cpu_ms_per_frame=%.3f "
            "cycles_m_per_frame=%.2f ghz=%.2f gpu_device_mib=%.1f textures_n=%llu meshes_n=%llu "
            "malloc_in_use_mib=%.1f malloc_blocks=%u malloc_allocated_mib=%.1f\n",
            measured_, mib(now.footprintBytes), mib(now.residentBytes),
            f64(now.instructions - lastTick_.instructions) / frames / 1e6, cpuMs / frames,
            f64(now.cycles - lastTick_.cycles) / frames / 1e6,
            cpuMs > 0 ? f64(now.cycles - lastTick_.cycles) / (cpuMs * 1e6) : 0.0, mib(res.deviceAllocatedBytes),
            static_cast<unsigned long long>(res.textureCount), static_cast<unsigned long long>(res.meshCount),
            f64(heap.size_in_use) / (1024.0 * 1024.0), heap.blocks_in_use,
            f64(heap.size_allocated) / (1024.0 * 1024.0));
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

    const f64 n = f64(measured_);
    const f64 wall = nowSeconds() - wallStart_;
    const ProcessStats end = processStats();
    const AllocCounts alloc = allocCounts();
    const Host::Render::Renderer::DrawCounters draws = renderer_.drawCounters();
    const Host::Render::Renderer::ResourceStats res = renderer_.resourceStats();

    std::printf("ZD_BENCH frames=%u size=%ux%u wall_s=%.3f\n", measured_, width, height, wall);

    // What the start-up cost before the first frame: the archives' index, the level's load, the renderer's set-up
    std::printf(
        "ZD_BENCH startup seconds=%.3f cpu_s=%.3f instructions_m=%.0f footprint_mib=%.1f peak_footprint_mib=%.1f\n",
        created_.ageSeconds, cpuSeconds(created_), f64(created_.instructions) / 1e6, mib(created_.footprintBytes),
        mib(created_.peakFootprintBytes));
    std::printf("ZD_BENCH cpu user_s=%.4f sys_s=%.4f total_ms_per_frame=%.4f instructions_per_frame=%.0f "
                "cycles_per_frame=%.0f energy_uj_per_frame=%.1f\n",
                end.userSeconds - start_.userSeconds, end.systemSeconds - start_.systemSeconds,
                (cpuSeconds(end) - cpuSeconds(start_)) * 1000.0 / n, f64(end.instructions - start_.instructions) / n,
                f64(end.cycles - start_.cycles) / n, f64(end.energyNanojoules - start_.energyNanojoules) / n / 1000.0);
    auto line = [](const char* key, const Spread& s) {
        std::printf("ZD_BENCH %s mean=%.4f median=%.4f p95=%.4f p99=%.4f max=%.4f\n", key, s.mean, s.median, s.p95,
                    s.p99, s.max);
    };

    line("frame_wall_ms", spread(frameWallMs_));
    line("frame_cpu_ms", spread(frameCpuMs_));
    u32 over50 = 0, over250 = 0;
    f64 stallMs = 0;
    for (f32 w : frameWallMs_) {
        if (w > 50) {
            over50++;
            stallMs += w;
        }

        if (w > 250) over250++;
    }

    std::printf("ZD_BENCH stalls over50ms=%u over250ms=%u stall_total_ms=%.1f\n", over50, over250, stallMs);
    std::printf("ZD_BENCH audio_mixer_ms_per_frame=%.4f gpu_wait_ms_per_frame=%.4f gpu_ms_per_frame=%.4f\n",
                audioMs_ / n, waitMs_ / n, renderer_.offscreenGpuMs());
    std::printf("ZD_BENCH memory_mib footprint_start=%.1f footprint_end=%.1f resident_end=%.1f peak_footprint=%.1f "
                "peak_resident=%.1f compressed=%.1f\n",
                mib(start_.footprintBytes), mib(end.footprintBytes), mib(end.residentBytes),
                mib(end.peakFootprintBytes), mib(end.peakResidentBytes), mib(end.compressedBytes));
    std::printf(
        "ZD_BENCH alloc_per_frame allocs=%.1f frees=%.1f reallocs=%.1f kib=%.1f main_allocs=%.1f main_frees=%.1f "
        "main_kib=%.1f\n",
        f64(alloc.allocs) / n, f64(alloc.frees) / n, f64(alloc.reallocs) / n, f64(alloc.bytes) / n / 1024.0,
        f64(alloc.mainAllocs) / n, f64(alloc.mainFrees) / n, f64(alloc.mainBytes) / n / 1024.0);
    std::printf("ZD_BENCH draws_per_frame render_passes=%.2f compute_passes=%.2f blit_passes=%.2f draws=%.1f "
                "triangles=%.0f dispatches=%.1f pipeline_sets=%.1f depth_stencil_sets=%.1f texture_binds=%.1f "
                "buffer_binds=%.1f bytes_binds=%.1f sampler_binds=%.1f\n",
                f64(draws.renderPasses) / n, f64(draws.computePasses) / n, f64(draws.blitPasses) / n,
                f64(draws.draws) / n, f64(draws.triangles) / n, f64(draws.dispatches) / n,
                f64(draws.pipelineStates) / n, f64(draws.depthStencilStates) / n, f64(draws.textureBinds) / n,
                f64(draws.bufferBinds) / n, f64(draws.bytesBinds) / n, f64(draws.samplerBinds) / n);

    std::printf(
        "ZD_BENCH redundant_per_frame pipeline_sets=%.1f depth_stencil_sets=%.1f texture_binds=%.1f buffer_binds=%.1f\n",
        f64(draws.pipelineRedundant) / n, f64(draws.depthStencilRedundant) / n, f64(draws.textureRedundant) / n,
        f64(draws.bufferRedundant) / n);
    std::printf("ZD_BENCH creates_per_frame buffers=%.2f buffer_kib=%.1f textures=%.3f\n", f64(draws.bufferCreates) / n,
                f64(draws.bufferCreateBytes) / n / 1024.0, f64(draws.textureCreates) / n);
    std::printf("ZD_BENCH gpu_mib device_allocated=%.1f working_set_limit=%.1f game_textures=%.1f game_textures_n=%llu "
                "meshes=%.1f meshes_n=%llu targets=%.1f materials_n=%llu skinned_meshes_n=%llu\n",
                mib(res.deviceAllocatedBytes), mib(res.deviceWorkingSetBytes), mib(res.textureBytes),
                static_cast<unsigned long long>(res.textureCount), mib(res.meshBytes),
                static_cast<unsigned long long>(res.meshCount), mib(res.targetBytes),
                static_cast<unsigned long long>(res.materialCount),
                static_cast<unsigned long long>(res.skinnedMeshCount));
    for (const auto& [name, bytes] : res.targets)
        std::printf("ZD_BENCH target %s mib=%.2f\n", name.c_str(), mib(bytes));

    // The threads' CPU time over the run, by name
    std::map<std::string, f64> before, after;
    for (const ThreadCpu& t : threadsStart_) before[t.name] += t.seconds;
    for (const ThreadCpu& t : threadCpu()) after[t.name] += t.seconds;
    for (const auto& [name, seconds] : after) {
        const f64 delta = seconds - before[name];
        if (delta > 0.0005) std::printf("ZD_BENCH thread %s cpu_ms_per_frame=%.4f\n", name.c_str(), delta * 1000.0 / n);
    }

    Gear::perf::summary(stdout);
    if (Gear::switchGet("ZD_BENCH_LARGE"))
        for (const std::string& site : largeSites(40)) std::printf("ZD_BENCH large %s\n", site.c_str());
    if (allocSites_)
        for (const std::string& site : allocSites(40)) std::printf("ZD_BENCH site %s\n", site.c_str());
    std::fflush(stdout);
}

}  // namespace Host::App::Bench
