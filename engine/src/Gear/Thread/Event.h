#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>

#include "Gear/Types.h"

// Event: a signal one thread sends and another waits for (one concept of Gear/Thread).
//
// The exe's wrapper is 0x475610: CreateEventA(NULL, bManualReset, FALSE, NULL) with a label that is only kept for the
// debugger ("K3D_StartJob", "K3D_FinishJob", "K3D_Suspend": the K3D device makes them in 0x4777D0). The render thread's
// two events are auto-reset: a wait that returns clears the signal, and a signal sent while nobody waits is kept until
// the next wait (one, not counted). [V] 2026-11-30 (docs/after-finishing/render-thread.md, 1.1).
// Ours: a mutex and a condition variable; the same two behaviours (auto-reset and manual-reset), nothing else.
namespace Gear {

class Event {
public:
    // `manualReset` false is the render thread's: a wait consumes the signal
    explicit Event(const char* label = "", bool manualReset = false, bool signaled = false)
        : label_(label), manualReset_(manualReset), signaled_(signaled) {}

    Event(const Event&) = delete;
    Event& operator=(const Event&) = delete;

    // SetEvent: wakes one waiter (the auto-reset event) or all (the manual-reset one)
    void signal() {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            signaled_ = true;
        }

        changed_.notify_all();
    }

    // ResetEvent
    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        signaled_ = false;
    }

    // WaitForSingleObject(INFINITE)
    void wait() {
        std::unique_lock<std::mutex> lock(mutex_);
        changed_.wait(lock, [this] { return signaled_; });
        if (!manualReset_) signaled_ = false;
    }

    // WaitForSingleObject(milliseconds): true when the event was signaled, false when the time ran out
    bool waitFor(u32 milliseconds) {
        std::unique_lock<std::mutex> lock(mutex_);
        if (!changed_.wait_for(lock, std::chrono::milliseconds(milliseconds), [this] { return signaled_; }))
            return false;
        if (!manualReset_) signaled_ = false;
        return true;
    }

    // Whether it is signaled now (a manual-reset event's state; an auto-reset one's pending signal)
    bool signaled() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return signaled_;
    }

    const char* label() const { return label_; }

private:
    const char* label_;
    const bool manualReset_;
    mutable std::mutex mutex_;
    std::condition_variable changed_;
    bool signaled_;
};

}  // namespace Gear
