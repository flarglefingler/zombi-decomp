#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

#include "big/archive.h"
#include "snd/slib/mixer.h"
#include "snd/slib/wave.h"

// Wave data for voices, loaded on a background thread (the original's "SLib Streaming
// Thread", 0x5D3900). Waves in the SndStream_Common archives (ambience beds, music, voice)
// and very long ones are streamed: a ring buffer per voice is refilled from the archive in
// small reads, so a 57-second bed never sits unpacked in memory. The rest are loaded whole
// once and kept, like SLib's resident waves.
namespace snd {

class Streamer {
public:
    // background: false for offline rendering, where the caller runs flush() itself.
    explicit Streamer(const big::Library& library, bool background = true);
    ~Streamer();

    // A source for one voice of `waveKey`. nullptr if the wave can't be played.
    std::shared_ptr<Source> open(u32 waveKey, const WaveFormat& format, bool loop);

    size_t activeStreams() const;
    // A level state changed (SLib's reset, System::worldReinit): the resident waves the new state
    // doesn't open again within kTrimDelay, and no voice plays, are let go (they load again from the
    // archive, the same samples, when something opens them). Nothing is dropped when no thread runs.
    void levelChanged();
    // Loads every pending resident wave and fills every stream before returning. Only for a
    // Streamer without its background thread (offline rendering and tests).
    void flush();

    struct Pcm;
    class StreamSource;

private:
    void run();
    bool work();  // one pass over the jobs and streams; true if anything was done

    const big::Library& lib_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    bool quit_ = false;
    u64 generation_ = 0;                          // levelChanged's count; open() stamps a wave with it
    std::chrono::steady_clock::time_point trimAt_;  // when the waves of an older generation are let go
    bool trimPending_ = false;
    std::deque<std::pair<u32, std::shared_ptr<Pcm>>> loads_;
    std::unordered_map<u32, std::shared_ptr<Pcm>> resident_;
    std::vector<std::weak_ptr<StreamSource>> streams_;
    std::thread thread_;
};

}  // namespace snd
