#pragma once

#include <atomic>
#include <functional>
#include <string>
#include <thread>

#include "Gear/Types.h"

// Thread: a named thread with a stop flag (one concept of Gear/Thread).
//
// The exe's wrapper is 0x475A40: an object whose +0 is the address of the "armed" flag, +4 the stop flag, +8 the
// handle and +0xC the id, made by CreateThread suspended (stack 0x40000, the ideal processor of DAT_00D3015C, normal
// priority), named ("K3D_Render", 0xC699AC) and resumed; 0x476930 sets +4, signals the thread's wake event and waits
// for the handle. [V] 2026-11-30 (docs/after-finishing/render-thread.md, 1.1 and 3, Shutdown).
// Ours: a std::thread that sets its name (macOS: pthread_setname_np) and runs `body`, which polls stopRequested();
// stop() sets the flag and join() waits.
namespace Gear {

class Thread {
public:
    Thread() = default;
    ~Thread() { join(); }
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;

    // Starts the thread (not twice): `body` runs on it
    void start(const std::string& name, std::function<void()> body);

    // The stop flag (obj+4): set by stop(), read by the thread's body
    void stop() { stopRequested_.store(true, std::memory_order_release); }
    bool stopRequested() const { return stopRequested_.load(std::memory_order_acquire); }

    // Waits for the thread to end; a thread that was never started returns at once
    void join();

    bool running() const { return thread_.joinable(); }

private:
    std::thread thread_;
    std::atomic<bool> stopRequested_{false};
};

}  // namespace Gear
