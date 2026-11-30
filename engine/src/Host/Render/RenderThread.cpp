#include "Render/RenderThread.h"

#include <mutex>

#include "Gear/Logging/Log.h"

namespace Host::Render {
namespace {

double millisecondsSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace

RenderThread::RenderThread(Mode mode, Draw draw) : mode_(mode), draw_(std::move(draw)) {
    // 0x480690 makes the thread at the first hand-over (+0x133C is 0 until then); ours at the start, which is the same moment
    // for the host's purpose (its first hand-over follows at once)
    if (mode_ == Mode::Threaded) thread_.start("K3D_Render", [this] { drawLoop(); });
}

RenderThread::~RenderThread() { stop(); }

// 0x47F3F0: wait for Start; take the mutex, draw, signal Finish (inside the hold), let go; wait again. A stop is the
// thread's flag with a Start signal to wake it
void RenderThread::drawLoop() {
    for (;;) {
        start_.wait();
        Gear::RecursiveLock hold(device_);
        std::unique_ptr<FrameSubmission> submission = std::move(slot_);
        if (!submission && thread_.stopRequested()) return;
        if (submission) drawOne(*submission);
        finish_.signal();
    }
}

void RenderThread::drawOne(FrameSubmission& submission) {
    const auto started = std::chrono::steady_clock::now();
    try {
        draw_(submission);
    } catch (...) {
        failure_ = std::current_exception();
    }

    std::lock_guard<std::mutex> lock(timesMutex_);
    times_.drawMilliseconds += millisecondsSince(started);
    ++times_.frames;
}

void RenderThread::handOver(FrameSubmission&& submission) {
    waitFinished();  // 0x63BC00 step 1: 0x480BE0

    if (mode_ == Mode::Inline) {
        Gear::RecursiveLock hold(device_);
        drawOne(submission);
        if (failure_) std::rethrow_exception(std::exchange(failure_, nullptr));
        return;
    }

    // 0x480690: take the mutex, exchange the data, signal Start, let go
    Gear::RecursiveLock hold(device_);
    slot_ = std::make_unique<FrameSubmission>(std::move(submission));
    pending_.store(true, std::memory_order_release);
    start_.signal();
}

void RenderThread::waitFinished() {
    if (!pending_.load(std::memory_order_acquire)) {
        if (failure_) std::rethrow_exception(std::exchange(failure_, nullptr));
        return;
    }

    const auto started = std::chrono::steady_clock::now();
    finish_.wait();
    pending_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(timesMutex_);
        times_.waitMilliseconds += millisecondsSince(started);
    }

    if (failure_) std::rethrow_exception(std::exchange(failure_, nullptr));
}

void RenderThread::stop() {
    if (!thread_.running()) return;
    try {
        waitFinished();
    } catch (const std::exception& error) {
        LOG_ERROR("render thread: the last draw failed: %s", error.what());
    }

    thread_.stop();
    start_.signal();
    thread_.join();
}

RenderThread::Times RenderThread::takeTimes() {
    std::lock_guard<std::mutex> lock(timesMutex_);
    const Times out = times_;
    times_ = {};

    return out;
}

}  // namespace Host::Render
