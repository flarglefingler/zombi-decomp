// The frame's recycled GPU buffers (frame_buffers.h).
#include "render/metal/frame_buffers.h"

#include <algorithm>
#include <cstring>

namespace render {

namespace {

constexpr size_t kMinCapacity = 256;               // the smallest buffer (and Metal's constant-buffer offset alignment)
constexpr size_t kMaxPooledBytes = 96u << 20;      // what the free list holds at most; a returned buffer past it is let go

size_t capacityFor(size_t length) {
    size_t capacity = kMinCapacity;
    while (capacity < length) capacity <<= 1;
    return capacity;
}

}  // namespace

// The free list, shared with the completion handlers (they run on a thread of Metal's)
struct FrameBuffers::Shared {
    std::mutex mutex;
    std::map<size_t, std::vector<id<MTLBuffer>>> free;  // by capacity
    size_t pooledBytes = 0;
};

struct FrameBuffers::Frame {
    explicit Frame(u64 number, std::shared_ptr<Shared> shared) : number(number), shared(std::move(shared)) {}

    // Hands the frame's buffers back when it's over (no more are taken), has command buffers attached and all of
    // them have completed. Called with the free list's mutex held.
    void returnIfDone() {
        if (!closed || pending > 0 || attached.empty()) return;
        for (id<MTLBuffer> buffer : used) {
            const size_t capacity = size_t(buffer.length);
            if (shared->pooledBytes + capacity > kMaxPooledBytes) continue;
            shared->free[capacity].push_back(buffer);
            shared->pooledBytes += capacity;
        }
        used.clear();
        attached.clear();  // (the command buffers hold this frame through their handlers: the cycle ends here)
    }

    u64 number;  // the renderer's frame
    std::shared_ptr<Shared> shared;
    std::vector<id<MTLBuffer>> used;  // the buffers taken: the main thread's while the frame is open
    std::vector<id<MTLCommandBuffer>> attached;
    int pending = 0;                  // the attached command buffers not yet completed
    bool closed = false;              // a later frame has begun: no more buffers are taken
};

FrameBuffers::FrameBuffers() : shared_(std::make_shared<Shared>()) {}

FrameBuffers::~FrameBuffers() = default;

// The frame `frame` is the one buffers are taken for: the one before it is over
void FrameBuffers::begin(u64 frame) {
    if (frame_ && frame_->number == frame) return;
    if (frame_) {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        frame_->closed = true;
        frame_->returnIfDone();
    }
    frame_ = std::make_shared<Frame>(frame, shared_);
}

id<MTLBuffer> FrameBuffers::take(id<MTLDevice> device, u64 frame, const void* bytes, size_t length) {
    begin(frame);
    const size_t capacity = capacityFor(length);
    id<MTLBuffer> buffer = nil;
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        auto it = shared_->free.find(capacity);
        if (it != shared_->free.end() && !it->second.empty()) {
            buffer = it->second.back();
            it->second.pop_back();
            shared_->pooledBytes -= capacity;
        }
    }
    if (buffer) {
        reused_++;
    } else {
        buffer = [device newBufferWithLength:capacity options:MTLResourceStorageModeShared];
        made_++;
        if (!buffer) return nil;
    }
    if (bytes) {
        std::memcpy(buffer.contents, bytes, length);
    } else {
        std::memset(buffer.contents, 0, length);
    }
    frame_->used.push_back(buffer);
    return buffer;
}

void FrameBuffers::attach(u64 frame, id<MTLCommandBuffer> commandBuffer) {
    begin(frame);
    std::shared_ptr<Frame> f = frame_;
    {
        std::lock_guard<std::mutex> lock(shared_->mutex);
        if (std::find(f->attached.begin(), f->attached.end(), commandBuffer) != f->attached.end()) return;
        f->attached.push_back(commandBuffer);
        f->pending++;
    }
    [commandBuffer addCompletedHandler:^(id<MTLCommandBuffer>) {
        std::lock_guard<std::mutex> lock(f->shared->mutex);
        f->pending--;
        f->returnIfDone();
    }];
}

}  // namespace render
