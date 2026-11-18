#pragma once

#include <atomic>
#include <functional>
#include <future>
#include <list>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"

// The process-wide cache of decoded archive chunks. Archive (BigFile/Archive.h) reads a file through it: each chunk
// of the archive's unpacked address space is decoded (LZO) once, kept while the byte budget allows, and shared by
// every reader. `get` decodes on the calling thread; `request` decodes on two background worker threads, so a file
// that spans several chunks has them decoded side by side.
// Was: chunk_cache.h / chunk_cache.cpp.
// Format notes of the chunk table: tools/zombi/bfz.py.

namespace LyN::BigFile {

// A decoded archive chunk: the 512 KiB (at most) the archive's chunk table maps to a run of its
// unpacked address space, after the LZO decode (docs/formats/bfz.md).
struct ChunkKey {
    u64 archive = 0;  // Archive::id()
    u64 offset = 0;   // the chunk's offset in the archive's unpacked address space
    bool operator==(const ChunkKey& o) const { return archive == o.archive && offset == o.offset; }
};

// The one cache of decoded chunks, for every archive of the process, sized in bytes. Neighbouring
// files usually share a chunk, so a read of the next file finds it here. Before this each of the
// 531 archives kept its own six (110 to 135 MB held after a level's load).
//
// A chunk is decoded once even when two threads want it (the second waits for the first), and
// `request` decodes on the cache's worker threads, so a file that spans several chunks (the big
// textures) has them decoded side by side. The decode is a pure function of the file's bytes, so
// where and when it runs changes nothing in what a read returns.
class ChunkCache {
public:
    using Data = std::shared_ptr<const std::vector<u8>>;
    using Decode = std::function<Data()>;  // throws core::LoadError

    static ChunkCache& shared();

    // The chunk, from the cache or decoded by `decode` on this thread. Throws what `decode` throws.
    Data get(const ChunkKey& key, const Decode& decode);

    // The chunk, decoded on a worker thread if it isn't cached or on its way; wait with `.get()`.
    std::shared_future<Data> request(const ChunkKey& key, Decode decode);

    // Drops an archive's chunks (the archive is going away, and its id with it).
    void forget(u64 archive);

    struct Stats {
        u64 hits = 0;
        u64 misses = 0;
        u64 decodedBytes = 0;
        u64 heldBytes = 0;
    };

    Stats stats() const;

private:
    ChunkCache();

    struct KeyHash {
        static constexpr u64 kHashMultiplier = 0x9E3779B97F4A7C15ull;  // 2^64 / the golden ratio (a hash multiplier)

        size_t operator()(const ChunkKey& key) const { return size_t(key.archive * kHashMultiplier ^ key.offset); }
    };

    struct Entry {
        std::shared_future<Data> future;
        size_t bytes = 0;
        bool ready = false;
        std::list<ChunkKey>::iterator recent;  // while ready
    };

    class Workers;

    // The entry's future, and whether the caller made the entry (and has to decode it)
    std::pair<std::shared_future<Data>, std::shared_ptr<std::promise<Data>>> lookup(const ChunkKey& key);
    void decodeInto(const ChunkKey& key, const Decode& decode, const std::shared_ptr<std::promise<Data>>& promise);

    mutable std::mutex mutex_;
    std::unordered_map<ChunkKey, Entry, KeyHash> entries_;
    std::list<ChunkKey> recent_;  // the ready entries, the latest first
    size_t heldBytes_ = 0;
    size_t budgetBytes_;
    std::unique_ptr<Workers> workers_;
    std::atomic<u64> hits_{0};
    std::atomic<u64> misses_{0};
    std::atomic<u64> decodedBytes_{0};
};

}  // namespace LyN::BigFile
