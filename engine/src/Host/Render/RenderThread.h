#pragma once

#include <atomic>
#include <chrono>
#include <exception>
#include <functional>
#include <memory>
#include <mutex>
#include <string>

#include "Gear/Thread/Event.h"
#include "Gear/Thread/RecursiveMutex.h"
#include "Gear/Thread/Thread.h"
#include "Render/FrameSubmission.h"

// RenderThread: the exe's "K3D_Render" thread and its hand-over (docs/after-finishing/render-thread.md, 1.1 to 1.6), neutral
// of the renderer's backend: the main thread hands a frame's submission over and goes on with the next frame's update, the
// thread draws it.
//
// The exe's objects (the K3D device, 0x475BE0 and 0x4777D0): a recursive mutex (+0x1334), an auto-reset event "K3D_StartJob"
// (+0x134C) and one "K3D_FinishJob" (+0x1350), the thread (0x475A40, start routine 0x47F3F0). The main thread's hand-over
// (0x480690) takes the mutex, swaps the data, signals Start and lets go; the thread waits for Start, holds the mutex for
// the whole draw (0x480830) and signals Finish; the main thread waits for Finish (0x480BE0) before the next hand-over and
// at the frame's end, and its changes to the renderer's data wait for the mutex too (0x480640 / 0x480B60: lock(), unlock()).
// A draw in progress is therefore always waited out. [V] 2026-11-30.
//
// Two modes. Threaded: the draw runs on the thread. Inline: the draw runs on the caller's thread inside handOver(), the
// exe's threaded order with no concurrency (the oracle: a threaded run must give the same frames, bit for bit).
namespace Host::Render {

class RenderThread {
public:
    enum class Mode : u8 { Inline, Threaded };

    // What the thread does with a submission: draws it (runs on the thread in the threaded mode)
    using Draw = std::function<void(FrameSubmission&)>;

    RenderThread(Mode mode, Draw draw);
    ~RenderThread();
    RenderThread(const RenderThread&) = delete;
    RenderThread& operator=(const RenderThread&) = delete;

    // 0x63BC00 + 0x480690: waits for the draw before (0x480BE0), then hands `submission` over and starts the draw
    void handOver(FrameSubmission&& submission);

    // 0x480BE0: waits for the draw handed over last, if it is not finished (a no-op when none is pending)
    void waitFinished();

    // 0x6208B0, "render now": hands over and waits for the draw
    void drawAndWait(FrameSubmission&& submission) {
        handOver(std::move(submission));
        waitFinished();
    }

    // 0x480640 / 0x480B60: the device lock. Taking it waits out the draw in progress; whoever changes what the draw reads
    // (the scene's swap, the renderer's caches) holds it
    void lock() { device_.lock(); }
    void unlock() { device_.unlock(); }
    bool heldByThisThread() const { return device_.heldByThisThread(); }

    // 0x476930: stops the thread after the draw in progress (the frame handed over last is drawn first)
    void stop();

    Mode mode() const { return mode_; }
    bool threaded() const { return mode_ == Mode::Threaded; }

    // The time the main thread spent waiting for the draw in waitFinished() and handOver() since the last reset, the time
    // the draws took (0x469910 and 0x4698F0's stores, DAT_00D93A80 and DAT_00D93A84), in milliseconds, and the number of
    // frames drawn
    struct Times {
        double waitMilliseconds = 0;
        double drawMilliseconds = 0;
        u64 frames = 0;
    };

    Times takeTimes();

private:
    void drawLoop();
    void drawOne(FrameSubmission& submission);

    const Mode mode_;
    Draw draw_;
    Gear::RecursiveMutex device_;  // +0x1334
    Gear::Event start_{"K3D_StartJob"};  // +0x134C
    Gear::Event finish_{"K3D_FinishJob"};  // +0x1350
    Gear::Thread thread_;  // +0x133C
    std::unique_ptr<FrameSubmission> slot_;  // the hand-over's buffer (the item arrays' swap), under device_
    std::atomic<bool> pending_{false};  // +0x1348: a draw was started and Finish is not consumed
    std::exception_ptr failure_;  // a draw's exception, rethrown by the next waitFinished()

    // The times, under timesMutex_
    std::mutex timesMutex_;
    Times times_;
};

}  // namespace Host::Render
