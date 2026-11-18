#include "DataPack/ParallelFor.h"

#include <atomic>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace Host::DataPack {

unsigned resolveThreads(unsigned threads) {
    if (threads > 0) return threads;
    const unsigned machine = std::thread::hardware_concurrency();
    return machine > 0 ? machine : 1;
}

void parallelFor(size_t count, unsigned threads, size_t batch, const std::function<void(size_t)>& work) {
    threads = resolveThreads(threads);
    batch = batch > 0 ? batch : 1;
    std::atomic<size_t> next{0};
    std::atomic<bool> failed{false};
    std::exception_ptr error;
    std::mutex errorMutex;

    auto run = [&] {
        while (!failed) {
            const size_t first = next.fetch_add(batch);
            if (first >= count) return;
            const size_t last = std::min(count, first + batch);
            try {
                for (size_t index = first; index < last && !failed; index++) work(index);
            } catch (...) {
                std::lock_guard<std::mutex> lock(errorMutex);
                if (!error) error = std::current_exception();
                failed = true;
            }
        }
    };

    if (threads == 1) {
        run();
    } else {
        std::vector<std::thread> pool;
        for (unsigned i = 0; i < threads; i++) pool.emplace_back(run);
        for (std::thread& thread : pool) thread.join();
    }

    if (error) std::rethrow_exception(error);
}

}  // namespace Host::DataPack
