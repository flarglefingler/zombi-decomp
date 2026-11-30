#include "ThreadCheck.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "Gear/Thread/Event.h"
#include "Gear/Thread/RecursiveMutex.h"
#include "Gear/Thread/Thread.h"
#include "Gear/Types.h"

// The Gear/Thread checks: the events' two kinds, the mutex's depth, and the hand-over of the render thread (the exe's
// K3D_StartJob and K3D_FinishJob events and the device mutex, 0x480690 and 0x47F3F0) at its real rate. threadCheck is the
// body of `zd_dump --check-thread`.
namespace Host::Tools {
namespace {

// Frames the hand-over check passes (the design's number: docs/after-finishing/render-thread.md, 7.1 step 1)
constexpr u32 kHandOverFrames = 10000;

// How long a wait that must time out is given (milliseconds)
constexpr u32 kTimeoutMilliseconds = 20;

// How long the deadlock guard waits for the hand-over to end before it calls it stuck (seconds)
constexpr u32 kStuckSeconds = 30;

int failureCount = 0;

void expect(bool condition, const char* what) {
    std::printf("%s  %s\n", condition ? "ok  " : "FAIL", what);
    if (!condition) ++failureCount;
}

void eventKinds() {
    // An auto-reset event keeps one signal sent while nobody waits, and a wait consumes it
    Gear::Event autoReset("auto");
    autoReset.signal();
    autoReset.signal();
    expect(autoReset.waitFor(0), "auto-reset: a signal sent before the wait is kept");
    expect(!autoReset.waitFor(kTimeoutMilliseconds), "auto-reset: a wait consumes the signal (two signals are one)");

    // A manual-reset event stays signaled until it is reset
    Gear::Event manual("manual", true);
    expect(!manual.waitFor(kTimeoutMilliseconds), "manual-reset: unsignaled, a wait times out");
    manual.signal();
    expect(manual.waitFor(0) && manual.waitFor(0), "manual-reset: stays signaled across waits");
    manual.reset();
    expect(!manual.waitFor(kTimeoutMilliseconds), "manual-reset: reset clears it");
}

void mutexDepth() {
    Gear::RecursiveMutex mutex;
    expect(mutex.depth() == 0 && !mutex.heldByThisThread(), "mutex: depth 0 before a lock");
    mutex.lock();
    mutex.lock();
    expect(mutex.depth() == 2, "mutex: recursive for its owner, depth 2");

    // Another thread sees no hold of its own
    std::atomic<u32> otherDepth{99};
    Gear::Thread other;
    other.start("zd_check_other", [&] { otherDepth = mutex.depth(); });
    other.join();
    expect(otherDepth == 0, "mutex: another thread's depth is 0 while this one holds it");
    mutex.unlock();
    mutex.unlock();
    expect(mutex.depth() == 0, "mutex: depth 0 after the unlocks");

    // The owner's hold keeps another thread waiting until it lets go
    std::atomic<int> order{0};
    mutex.lock();
    Gear::Thread waiter;
    waiter.start("zd_check_waiter", [&] {
        mutex.lock();
        order = order == 1 ? 2 : -1;
        mutex.unlock();
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(kTimeoutMilliseconds));
    order = 1;
    mutex.unlock();
    waiter.join();
    expect(order == 2, "mutex: a second thread waits out the owner's hold");
}

// The render thread's protocol: the main thread fills a slot under the mutex and signals Start, the render thread
// waits for Start, takes the mutex, reads the slot, signals Finish and lets go; the main thread waits for Finish before
// the next hand-over (0x480BE0). Every frame must reach the render thread exactly once, in order.
void handOver() {
    Gear::RecursiveMutex device;
    Gear::Event start("K3D_StartJob");
    Gear::Event finish("K3D_FinishJob");
    Gear::Thread render;
    u32 slot = 0;  // under the mutex
    std::vector<u32> seen;
    seen.reserve(kHandOverFrames);

    render.start("zd_check_render", [&] {
        for (;;) {
            start.wait();
            if (render.stopRequested()) return;
            device.lock();
            seen.push_back(slot);
            finish.signal();
            device.unlock();
        }
    });

    for (u32 frame = 1; frame <= kHandOverFrames; ++frame) {
        device.lock();
        slot = frame;
        start.signal();
        device.unlock();
        if (!finish.waitFor(kStuckSeconds * 1000)) {
            expect(false, "hand-over: the render thread did not finish a frame (a lost wake-up or a deadlock)");
            render.stop();
            start.signal();
            return;
        }
    }

    render.stop();
    start.signal();
    render.join();
    bool inOrder = seen.size() == kHandOverFrames;
    for (u32 i = 0; inOrder && i < seen.size(); ++i) inOrder = seen[i] == i + 1;
    expect(inOrder, "hand-over: 10,000 frames each seen once, in order, no lost wake-up");
    expect(!render.running(), "hand-over: the thread ended at the stop (no deadlock)");
}

// A stop sent while the thread waits for Start, and a thread stopped before it ever got a frame
void stopWhileIdle() {
    Gear::Event start("K3D_StartJob");
    Gear::Thread render;
    render.start("zd_check_idle", [&] {
        while (!render.stopRequested()) start.wait();
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(kTimeoutMilliseconds));
    render.stop();
    start.signal();
    render.join();
    expect(!render.running(), "stop: a thread idle in its wait ends at the stop");

    Gear::Thread never;
    never.join();
    expect(!never.running(), "stop: a thread never started joins at once");
}

}  // namespace

int threadCheck() {
    eventKinds();
    mutexDepth();
    handOver();
    stopWhileIdle();
    std::printf("thread check: %s\n", failureCount ? "FAILED" : "all ok");

    return failureCount ? 1 : 0;
}

}  // namespace Host::Tools
