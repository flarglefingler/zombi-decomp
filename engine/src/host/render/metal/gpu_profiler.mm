#include "render/metal/gpu_profiler.h"


#include <algorithm>
#include <cstdlib>

#include "core/log.h"

namespace render {

std::unique_ptr<GpuProfiler> GpuProfiler::create(id<MTLDevice> device) {
    if (![device supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) {
        LOG_WARN("ZD_PROFILE: this GPU can't take timestamps at pass boundaries");
        return nullptr;
    }
    for (id<MTLCounterSet> set in device.counterSets) {
        if ([set.name isEqualToString:MTLCommonCounterSetTimestamp]) return std::make_unique<GpuProfiler>(device, set);
    }
    LOG_WARN("ZD_PROFILE: no timestamp counter set");
    return nullptr;
}

GpuProfiler::GpuProfiler(id<MTLDevice> device, id<MTLCounterSet> timestamps) {
    MTLCounterSampleBufferDescriptor* d = [MTLCounterSampleBufferDescriptor new];
    d.counterSet = timestamps;
    d.storageMode = MTLStorageModeShared;
    d.sampleCount = kMaxPasses * 2;
    for (Slot& s : slots_) {
        NSError* error = nil;
        s.buffer = [device newCounterSampleBufferWithDescriptor:d error:&error];
        if (!s.buffer) LOG_WARN("ZD_PROFILE: %s", error.localizedDescription.UTF8String);
    }
}

GpuProfiler::~GpuProfiler() {
    if (frames_) report();
}

void GpuProfiler::beginFrame() {
    current_ = (current_ + 1) % kSlots;
    slots_[current_].labels.clear();
}

bool GpuProfiler::take(const char* label, u32& index) {
    Slot& s = slots_[current_];
    if (!s.buffer || s.labels.size() >= kMaxPasses) return false;
    index = u32(s.labels.size()) * 2;
    s.labels.push_back(label);
    return true;
}

void GpuProfiler::attach(MTLRenderPassDescriptor* pass, const char* label) {
    u32 i;
    if (!take(label, i)) return;
    auto* a = pass.sampleBufferAttachments[0];
    a.sampleBuffer = slots_[current_].buffer;
    a.startOfVertexSampleIndex = i;
    a.endOfVertexSampleIndex = MTLCounterDontSample;
    a.startOfFragmentSampleIndex = MTLCounterDontSample;
    a.endOfFragmentSampleIndex = i + 1;
}

MTLComputePassDescriptor* GpuProfiler::computePass(const char* label) {
    MTLComputePassDescriptor* d = [MTLComputePassDescriptor computePassDescriptor];
    u32 i;
    if (take(label, i)) {
        d.sampleBufferAttachments[0].sampleBuffer = slots_[current_].buffer;
        d.sampleBufferAttachments[0].startOfEncoderSampleIndex = i;
        d.sampleBufferAttachments[0].endOfEncoderSampleIndex = i + 1;
    }
    return d;
}

MTLBlitPassDescriptor* GpuProfiler::blitPass(const char* label) {
    MTLBlitPassDescriptor* d = [MTLBlitPassDescriptor blitPassDescriptor];
    u32 i;
    if (take(label, i)) {
        d.sampleBufferAttachments[0].sampleBuffer = slots_[current_].buffer;
        d.sampleBufferAttachments[0].startOfEncoderSampleIndex = i;
        d.sampleBufferAttachments[0].endOfEncoderSampleIndex = i + 1;
    }
    return d;
}

void GpuProfiler::endFrame(id<MTLCommandBuffer> cb, f64 cpuMs) {
    Slot* slot = &slots_[current_];
    std::vector<std::string> labels = slot->labels;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        // Stage-boundary timestamps are in nanoseconds on Apple GPUs. Passes overlap (the next
        // pass's vertex work starts before the previous one's fragments finish, and a frame's
        // first pass before the previous frame's last one ends), so a pass is charged the time
        // from the previous pass's end (or its own start, if later) to its end.
        NSData* data = labels.empty() ? nil : [slot->buffer resolveCounterRange:NSMakeRange(0, labels.size() * 2)];
        const auto* ts = data ? static_cast<const MTLCounterResultTimestamp*>(data.bytes) : nullptr;
        std::lock_guard<std::mutex> lock(mutex_);
        u64& previousEnd = lastEnd_;
        for (size_t i = 0; ts && i < labels.size(); i++) {
            const u64 a = ts[2 * i].timestamp, b = ts[2 * i + 1].timestamp;
            if (a == MTLCounterErrorValue || b == MTLCounterErrorValue || b < a || a == 0) continue;
            const u64 from = std::max(a, previousEnd);
            auto& p = passes_[labels[i]];
            p.first += b > from ? f64(b - from) * 1e-6 : 0.0;
            p.second++;
            previousEnd = std::max(previousEnd, b);
        }
        frameGpuMs_ += (done.GPUEndTime - done.GPUStartTime) * 1000.0;
        frameCpuMs_ += cpuMs;
        frames_++;
        if (++framesSinceReport_ >= 120) report();
    }];
}

void GpuProfiler::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    passes_.clear();
    frameGpuMs_ = frameCpuMs_ = 0;
    frames_ = framesSinceReport_ = 0;
}

void GpuProfiler::report() {
    if (!frames_) return;
    std::vector<std::pair<std::string, f64>> rows;
    for (auto& [label, p] : passes_) {
        const f64 perFrame = f64(p.second) / frames_;  // passes with this label per frame
        char count[32] = "";
        if (perFrame > 1.05) std::snprintf(count, sizeof(count), " (x%.1f)", perFrame);
        rows.push_back({label + count, p.second ? p.first / frames_ : 0});
    }
    std::sort(rows.begin(), rows.end(), [](auto& a, auto& b) { return a.second > b.second; });
    f64 busy = 0;
    for (auto& row : rows) busy += row.second;
    // busy: the passes' charged time, what a frame costs when frames run back to back; the
    // command buffer time also counts the overlap with the frames before and after.
    LOG_INFO("profile over %u frames: GPU busy %.2f ms per frame (command buffer %.2f ms), CPU encode %.2f ms", frames_, busy,
             frameGpuMs_ / frames_, frameCpuMs_ / frames_);
    for (auto& [label, ms] : rows) LOG_INFO("  %8.3f ms  %s", ms, label.c_str());
    framesSinceReport_ = 0;
}

}  // namespace render
