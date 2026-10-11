#pragma once

#include <deque>
#include <memory>

#include "big/archive.h"
#include "bink/stream.h"
#include "snd/slib/mixer.h"

namespace bink {

// bink::BinkPlayerInterface / BinkPlayer in ZOMBI.exe. The full-screen worker
// (0x6AF4A0 -> 0x6AF890) and animated-texture worker (0x6AF600 -> 0x6AFA10)
// share open, frame, wait, pause and close. This host instance uses the same decoded
// planes and clocks for either destination; the caller chooses where to draw its frame.
class Player {
public:
    Player(const big::Library& library, u32 bikKey, snd::Mixer* mixer = nullptr, bool loop = false);
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    bool update(double dt);  // true when the visible frame changed
    const Frame* frame() const { return current_ ? &*current_ : nullptr; }
    bool finished() const { return finished_; }
    bool paused() const { return paused_; }
    void pause(bool value);
    void close();
    double time() const { return time_; }
    double duration() const { return stream_ ? stream_->duration() : 0.0; }

private:
    class AudioSource;
    void feedAudio();

    std::unique_ptr<Stream> stream_;
    std::deque<Frame> future_;
    std::unique_ptr<Frame> current_;
    std::shared_ptr<AudioSource> audio_;
    snd::Mixer* mixer_ = nullptr;
    snd::Mixer::VoiceId voice_ = 0;
    double time_ = 0;
    bool loop_ = false;
    bool paused_ = false;
    bool finished_ = false;
    bool endSeen_ = false;
};

}  // namespace bink
