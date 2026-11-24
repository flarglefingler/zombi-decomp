// GpuProfiler (source): per-pass GPU timing for the renderer (ZD_PROFILE=1).
//
// Every pass the renderer encodes asks for a pair of timestamps (start and end of the pass); when a frame's command
// buffer completes the pairs are resolved, charged to the pass's label and averaged, and a table of the passes by time
// is logged every 120 frames (and when the profiler is destroyed). Three frames' sample buffers are in flight at once.
// The class is declared in GpuProfiler.h.
//
// Was: gpu_profiler.mm (in the debug draws' file until wave 6a, now a concept of its own).

#include "Render/Metal/GpuProfiler.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

#include "Gear/Logging/Log.h"
#include "Gear/Logging/Trace.h"

namespace Host::Render {

namespace {

// A report is logged after this many frames
constexpr u32 kFramesPerReport = 120;

// A label that comes up more than this many times per frame is reported with its count (" (x2.0)")
constexpr f64 kRepeatedPassThreshold = 1.05;
constexpr size_t kCountTextSize = 32;

// Stage-boundary timestamps are in nanoseconds on Apple GPUs; the table is in milliseconds
constexpr f64 kNanosecondsToMilliseconds = 1e-6;

// The command buffer's GPU times are in seconds
constexpr f64 kSecondsToMilliseconds = 1000.0;

}  // namespace

std::unique_ptr<GpuProfiler> GpuProfiler::create(id<MTLDevice> device) {
    if (![device supportsCounterSampling:MTLCounterSamplingPointAtStageBoundary]) {
        LOG_WARN("ZD_PROFILE: this GPU can't take timestamps at pass boundaries");
        return nullptr;
    }

    for (id<MTLCounterSet> counterSet in device.counterSets) {
        if ([counterSet.name isEqualToString:MTLCommonCounterSetTimestamp]) {
            return std::make_unique<GpuProfiler>(device, counterSet);
        }
    }

    LOG_WARN("ZD_PROFILE: no timestamp counter set");
    return nullptr;
}

GpuProfiler::GpuProfiler(id<MTLDevice> device, id<MTLCounterSet> timestamps) {
    MTLCounterSampleBufferDescriptor* descriptor = [MTLCounterSampleBufferDescriptor new];
    descriptor.counterSet = timestamps;
    descriptor.storageMode = MTLStorageModeShared;
    descriptor.sampleCount = kMaxPasses * 2;  // a start and an end sample for each pass
    for (Slot& slot : slots_) {
        NSError* error = nil;
        slot.buffer = [device newCounterSampleBufferWithDescriptor:descriptor error:&error];
        if (!slot.buffer) LOG_WARN("ZD_PROFILE: %s", error.localizedDescription.UTF8String);
    }
}

GpuProfiler::~GpuProfiler() {
    if (frames_) report();
}

void GpuProfiler::beginFrame() {
    current_ = (current_ + 1) % kSlots;
    slots_[current_].labels.clear();
}

// Reserves a pass's pair of samples in this frame's buffer: index is the start sample, index + 1 the end sample
bool GpuProfiler::take(const char* label, u32& index) {
    Slot& slot = slots_[current_];
    if (!slot.buffer || slot.labels.size() >= kMaxPasses) return false;
    index = u32(slot.labels.size()) * 2;
    slot.labels.push_back(label);

    return true;
}

void GpuProfiler::attach(MTLRenderPassDescriptor* renderPass, const char* label) {
    u32 sampleIndex;
    if (!take(label, sampleIndex)) return;
    auto* attachment = renderPass.sampleBufferAttachments[0];
    attachment.sampleBuffer = slots_[current_].buffer;
    attachment.startOfVertexSampleIndex = sampleIndex;
    attachment.endOfVertexSampleIndex = MTLCounterDontSample;
    attachment.startOfFragmentSampleIndex = MTLCounterDontSample;
    attachment.endOfFragmentSampleIndex = sampleIndex + 1;
}

MTLComputePassDescriptor* GpuProfiler::computePass(const char* label) {
    MTLComputePassDescriptor* descriptor = [MTLComputePassDescriptor computePassDescriptor];
    u32 sampleIndex;
    if (take(label, sampleIndex)) {
        descriptor.sampleBufferAttachments[0].sampleBuffer = slots_[current_].buffer;
        descriptor.sampleBufferAttachments[0].startOfEncoderSampleIndex = sampleIndex;
        descriptor.sampleBufferAttachments[0].endOfEncoderSampleIndex = sampleIndex + 1;
    }

    return descriptor;
}

MTLBlitPassDescriptor* GpuProfiler::blitPass(const char* label) {
    MTLBlitPassDescriptor* descriptor = [MTLBlitPassDescriptor blitPassDescriptor];
    u32 sampleIndex;
    if (take(label, sampleIndex)) {
        descriptor.sampleBufferAttachments[0].sampleBuffer = slots_[current_].buffer;
        descriptor.sampleBufferAttachments[0].startOfEncoderSampleIndex = sampleIndex;
        descriptor.sampleBufferAttachments[0].endOfEncoderSampleIndex = sampleIndex + 1;
    }

    return descriptor;
}

void GpuProfiler::endFrame(id<MTLCommandBuffer> commandBuffer, f64 cpuMs) {
    Slot* slot = &slots_[current_];
    std::vector<std::string> labels = slot->labels;
    [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer> completed) {
      // Stage-boundary timestamps are in nanoseconds on Apple GPUs. Passes overlap (the next
      // pass's vertex work starts before the previous one's fragments finish, and a frame's
      // first pass before the previous frame's last one ends), so a pass is charged the time
      // from the previous pass's end (or its own start, if later) to its end.
      NSData* data = labels.empty() ? nil : [slot->buffer resolveCounterRange:NSMakeRange(0, labels.size() * 2)];
      const auto* timestamps = data ? static_cast<const MTLCounterResultTimestamp*>(data.bytes) : nullptr;
      std::lock_guard<std::mutex> lock(mutex_);
      u64& previousEnd = lastEnd_;

      for (size_t i = 0; timestamps && i < labels.size(); i++) {
          const u64 passStart = timestamps[2 * i].timestamp;
          const u64 passEnd = timestamps[2 * i + 1].timestamp;
          if (passStart == MTLCounterErrorValue || passEnd == MTLCounterErrorValue || passEnd < passStart ||
              passStart == 0) {
              continue;
          }

          const u64 chargedFrom = std::max(passStart, previousEnd);
          auto& totals = passes_[labels[i]];
          totals.first += passEnd > chargedFrom ? f64(passEnd - chargedFrom) * kNanosecondsToMilliseconds : 0.0;
          totals.second++;
          previousEnd = std::max(previousEnd, passEnd);
      }

      frameGpuMs_ += (completed.GPUEndTime - completed.GPUStartTime) * kSecondsToMilliseconds;
      frameCpuMs_ += cpuMs;
      frames_++;
      if (++framesSinceReport_ >= kFramesPerReport) report();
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
    for (auto& [label, totals] : passes_) {
        const f64 perFrame = f64(totals.second) / frames_;  // passes with this label per frame
        char count[kCountTextSize] = "";
        if (perFrame > kRepeatedPassThreshold) std::snprintf(count, sizeof(count), " (x%.1f)", perFrame);
        rows.push_back({label + count, totals.second ? totals.first / frames_ : 0});
    }

    std::sort(rows.begin(), rows.end(), [](auto& left, auto& right) { return left.second > right.second; });
    f64 busy = 0;
    for (auto& row : rows) busy += row.second;

    // busy: the passes' charged time, what a frame costs when frames run back to back; the
    // command buffer time also counts the overlap with the frames before and after.
    Gear::traceWrite(
        Gear::Channel::GpuProfile,
        "profile over %u frames: GPU busy %.2f ms per frame (command buffer %.2f ms), CPU encode %.2f ms\n", frames_,
        busy, frameGpuMs_ / frames_, frameCpuMs_ / frames_);
    for (auto& [label, ms] : rows) Gear::traceWrite(Gear::Channel::GpuProfile, "  %8.3f ms  %s\n", ms, label.c_str());
    framesSinceReport_ = 0;
}

}  // namespace Host::Render
