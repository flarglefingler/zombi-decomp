#pragma once

#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <semaphore>
#include <thread>
#include <unordered_map>
#include <vector>

#include "BigFile/Archive.h"
#include "Sound/SLib/Mixer/SLibMixer.h"
#include "Sound/SLib/Resources/Wave.h"

// The wave data of the voices, loaded on a background thread (the original's "SLib Streaming Thread", 0x5D3900).
//   Streamer   hands a voice its Source: a wave in a SndStream_Common archive (ambience beds, music, voice) and a very
//              long one is streamed (a ring buffer per voice, refilled from the archive in small reads, so a
//              57-second bed never sits unpacked in memory); the rest are loaded whole once and kept, like SLib's
//              resident waves. Streamer::StreamSource is the streamed Source (defined in SLibStream.cpp).
// Not merged from other files (SLibStream.h / SLibStream.cpp). Docs: docs/formats/sound.md, docs/performance_report.md
// (the audio thread), docs/after-finishing/lyn-log-codes.md (the 9004 and 9005 lines).

namespace LyN::Sound {

class Streamer {
public:
    // background: false for offline rendering, where the caller runs flush() itself.
    explicit Streamer(const LyN::BigFile::Library& library, bool background = true);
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

    // Sleeps until something wakes the thread (open, a stream read that made room, quit) or, while waves are
    // waiting to be let go, until that time
    void sleep();

    const LyN::BigFile::Library& lib_;
    mutable std::mutex mutex_;

    // The thread's wake-up: the audio thread's reads release it (a stream read that left room for a block), so
    // it sleeps until there is something to refill and no longer polls every 5 ms. A semaphore, not a condition
    // variable, because a release before the thread waits is not lost and needs no lock in the audio callback;
    // the thread takes every release that has piled up before it looks for work.
    std::shared_ptr<std::counting_semaphore<>> wake_ = std::make_shared<std::counting_semaphore<>>(0);
    bool quit_ = false;
    u64 generation_ = 0;                          // levelChanged's count; open() stamps a wave with it
    std::chrono::steady_clock::time_point trimAt_;  // when the waves of an older generation are let go
    bool trimPending_ = false;
    std::deque<std::pair<u32, std::shared_ptr<Pcm>>> loads_;
    std::unordered_map<u32, std::shared_ptr<Pcm>> resident_;
    std::vector<std::weak_ptr<StreamSource>> streams_;
    std::thread thread_;
};

}  // namespace LyN::Sound
