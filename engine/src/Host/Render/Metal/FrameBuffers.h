#pragma once

// The GPU buffers a frame makes for itself (a skinned part's bone palette, the particle, trail, effect
// and sprite vertices, FIRe's display list), recycled instead of made again (docs/performance_report.md,
// F3: 31 to 138 new buffers a frame, 164 to 490 KiB, 2 to 6 % of the CPU in the driver's allocator).
//
// A buffer taken for a frame is shared storage with the bytes asked for, and is the frame's until the
// command buffer that draws it has completed on the GPU: then it goes back to a free list, by capacity
// (a power of two), for a later frame. Nothing is overwritten while the GPU can still read it, however
// many frames are in flight (the window keeps three, the benchmark three, a PNG sequence as many as it
// commits before waiting): a buffer is reused only after its frame's completion handlers have all run.
// A frame whose command buffer is never attached just lets its buffers go (the command buffer keeps
// them alive until it completes), so the worst case is what every frame did before.
//
// A frame is the renderer's encode call (Impl::shFrameStamp). A buffer is valid for that frame only:
// the draw lists that hold one (a DrawItem's palette) are rebuilt every frame.
//
// Implemented in FrameBuffers.mm; the renderer owns one (Renderer::Impl) and FirePass takes it by reference.

#include "Render/MetalForPlainCpp.h"

#include <cstddef>
#include <memory>

#include "Gear/Types.h"

namespace Host::Render {

class FrameBuffers {
public:
    FrameBuffers();
    ~FrameBuffers();

    // A shared-storage buffer of at least `length` bytes holding `bytes` (zeros when null), for `frame`
    id<MTLBuffer> take(id<MTLDevice> device, u64 frame, const void* bytes, size_t length);

    // The command buffer that carries `frame`'s draws: when it completes, the frame's buffers are free
    // again. Each of the frame's command buffers is attached once (a repeat is ignored).
    void attach(u64 frame, id<MTLCommandBuffer> commandBuffer);

    // Buffers made, and buffers handed out again from the free list, since the start (the counters)
    u64 made() const { return made_; }
    u64 reused() const { return reused_; }

private:
    struct Shared;  // the free list, which the completion handlers (another thread) return buffers to
    struct Frame;
    void begin(u64 frame);

    std::shared_ptr<Shared> shared_;
    std::shared_ptr<Frame> frame_;  // the frame buffers are being taken for
    u64 made_ = 0;
    u64 reused_ = 0;
};

}  // namespace Host::Render
