#include "Gear/Thread/Thread.h"

#include <pthread.h>

namespace Gear {

void Thread::start(const std::string& name, std::function<void()> body) {
    if (thread_.joinable()) return;
    stopRequested_.store(false, std::memory_order_release);
    thread_ = std::thread([name, body = std::move(body)] {
#ifdef __APPLE__
        pthread_setname_np(name.c_str());
#endif
        body();
    });
}

void Thread::join() {
    if (thread_.joinable()) thread_.join();
}

}  // namespace Gear
