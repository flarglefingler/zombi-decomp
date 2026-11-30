#pragma once

#include <atomic>
#include <mutex>

#include "Gear/Types.h"

// RecursiveMutex: the lock the render thread holds for a whole draw and the main thread takes to change what the draw
// reads (one concept of Gear/Thread).
//
// The exe's is a Win32 mutex (CreateMutexA(NULL, FALSE, NULL), K3D device +0x1334, 0x475BE0), recursive for its owner,
// with a depth counter kept beside it in a thread-local slot (DAT_00D93CB4: 0x480640 takes the mutex and adds 1,
// 0x480B60 subtracts 1 and releases). The depth is read: six K3D mutators test it and queue their change when the
// calling thread holds no lock (docs/after-finishing/render-thread.md, 1.5). [V] 2026-11-30.
// Ours: a std::recursive_mutex and the owner's depth, which heldByThisThread() and depth() answer for the calling thread.
namespace Gear {

class RecursiveMutex {
public:
    RecursiveMutex() = default;
    RecursiveMutex(const RecursiveMutex&) = delete;
    RecursiveMutex& operator=(const RecursiveMutex&) = delete;

    // 0x480640: takes the mutex (waits for another thread's hold) and adds one to the calling thread's depth
    void lock() {
        mutex_.lock();
        owner_.store(threadId(), std::memory_order_relaxed);
        ++depth_;
    }

    // 0x480B60: subtracts one and, at zero, lets the mutex go
    void unlock() {
        if (--depth_ == 0) owner_.store(0, std::memory_order_relaxed);
        mutex_.unlock();
    }

    // The calling thread's hold: 0 when it holds none (what the mutators test)
    u32 depth() const { return owner_.load(std::memory_order_relaxed) == threadId() ? depth_ : 0; }
    bool heldByThisThread() const { return depth() != 0; }

private:
    // A number for the calling thread, never 0
    static u64 threadId() {
        static std::atomic<u64> next{1};
        thread_local const u64 id = next.fetch_add(1);
        return id;
    }

    std::recursive_mutex mutex_;
    std::atomic<u64> owner_{0};
    u32 depth_ = 0;  // the owner's, written and read by the owner only
};

// Takes the mutex for a scope
class RecursiveLock {
public:
    explicit RecursiveLock(RecursiveMutex& mutex) : mutex_(mutex) { mutex_.lock(); }
    ~RecursiveLock() { mutex_.unlock(); }
    RecursiveLock(const RecursiveLock&) = delete;
    RecursiveLock& operator=(const RecursiveLock&) = delete;

private:
    RecursiveMutex& mutex_;
};

}  // namespace Gear
