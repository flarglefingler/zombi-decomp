#include "BigFile/ChunkCache.h"

#include <condition_variable>
#include <cstdlib>
#include <deque>
#include <thread>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/ThreadQos.h"

// The implementation of the chunk cache: the lookup that makes one entry per chunk (the first asker decodes it, the
// others wait on its future), the decode that publishes the chunk and drops the least recently used ones over the
// byte budget, and the two worker threads that decode what `request` asks for.
// Was: chunk_cache.cpp.

namespace LyN::BigFile {
namespace {

constexpr unsigned kMegabyteShift = 20;  // megabytes to bytes

// 96 chunks: with the load order's locality (a texture, then the next one's archive...) fewer decodes than
// the six chunks of each archive the cache replaces made, at 48 of the 110 to 135 MB those held
constexpr size_t kDefaultBudgetBytes = size_t(48) << kMegabyteShift;
constexpr unsigned kWorkerCount = 2;  // the decoder threads of `request`

}  // namespace

// The threads that decode the chunks asked for with `request`. The player waits for what they make
// (a level's textures), so they run at the user-initiated quality of service.
class ChunkCache::Workers {
public:
    Workers() {
        for (unsigned i = 0; i < kWorkerCount; i++) threads_.emplace_back([this] { run(); });
    }

    // (the cache, and with it the workers, is never destroyed)

    void submit(std::function<void()> job) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            jobs_.push_back(std::move(job));
        }

        wake_.notify_one();
    }

private:
    void run() {
        Gear::setThreadQos(Gear::ThreadQos::UserInitiated);
        for (;;) {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this] { return !jobs_.empty(); });
                job = std::move(jobs_.front());
                jobs_.pop_front();
            }

            job();
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::function<void()>> jobs_;
    std::vector<std::thread> threads_;
};

ChunkCache::ChunkCache() : budgetBytes_(kDefaultBudgetBytes) {
    if (const char* megabytes = Gear::switchGet("ZD_CHUNK_CACHE_MB")) {
        budgetBytes_ = size_t(std::atoi(megabytes)) << kMegabyteShift;  // (experiments)
    }
}

ChunkCache& ChunkCache::shared() {
    static ChunkCache* cache = new ChunkCache;  // (never destroyed: a worker may still run at exit)
    return *cache;
}

std::pair<std::shared_future<ChunkCache::Data>, std::shared_ptr<std::promise<ChunkCache::Data>>>
ChunkCache::lookup(const ChunkKey& key) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (auto it = entries_.find(key); it != entries_.end()) {
        if (it->second.ready) recent_.splice(recent_.begin(), recent_, it->second.recent);
        hits_++;
        return {it->second.future, nullptr};
    }

    misses_++;
    auto promise = std::make_shared<std::promise<Data>>();
    Entry& entry = entries_[key];
    entry.future = promise->get_future().share();

    return {entry.future, promise};
}

void ChunkCache::decodeInto(const ChunkKey& key, const Decode& decode,
                            const std::shared_ptr<std::promise<Data>>& promise) {
    Data data;
    try {
        data = decode();
    } catch (...) {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            entries_.erase(key);  // (a failed chunk isn't remembered: the next read tries it again)
        }

        promise->set_exception(std::current_exception());
        return;
    }

    decodedBytes_ += data->size();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (auto it = entries_.find(key); it != entries_.end()) {
            it->second.bytes = data->size();
            it->second.ready = true;
            recent_.push_front(key);
            it->second.recent = recent_.begin();
            heldBytes_ += data->size();
            while (heldBytes_ > budgetBytes_ && recent_.size() > 1) {
                const ChunkKey oldest = recent_.back();
                recent_.pop_back();
                const auto old = entries_.find(oldest);
                heldBytes_ -= old->second.bytes;
                entries_.erase(old);
            }
        }
    }

    promise->set_value(data);
}

ChunkCache::Data ChunkCache::get(const ChunkKey& key, const Decode& decode) {
    auto [future, promise] = lookup(key);
    if (promise) decodeInto(key, decode, promise);
    return future.get();
}

std::shared_future<ChunkCache::Data> ChunkCache::request(const ChunkKey& key, Decode decode) {
    auto [future, promise] = lookup(key);
    if (promise) {
        Workers* workers;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!workers_) workers_ = std::make_unique<Workers>();
            workers = workers_.get();
        }

        workers->submit([this, key, decode = std::move(decode), promise] { decodeInto(key, decode, promise); });
    }

    return future;
}

void ChunkCache::forget(u64 archive) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto it = recent_.begin(); it != recent_.end();) {
        if (it->archive != archive) {
            ++it;
            continue;
        }

        const auto entry = entries_.find(*it);
        heldBytes_ -= entry->second.bytes;
        entries_.erase(entry);
        it = recent_.erase(it);
    }
}

ChunkCache::Stats ChunkCache::stats() const {
    Stats result;
    result.hits = hits_;
    result.misses = misses_;
    result.decodedBytes = decodedBytes_;
    std::lock_guard<std::mutex> lock(mutex_);
    result.heldBytes = heldBytes_;

    return result;
}

}  // namespace LyN::BigFile
