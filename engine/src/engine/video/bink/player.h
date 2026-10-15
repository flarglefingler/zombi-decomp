#pragma once

#include <deque>
#include <memory>

#include "big/archive.h"
#include "bink/stream.h"
#include "snd/slib/mixer.h"

namespace bink {

// bink::BinkPlayerInterface / BinkPlayer in ZOMBI.exe. Its "BinkLyN" thread (0x6AF4A0) opens the
// clip (0x6AED50) and runs the frame worker 0x6AF890 until it returns 0 (0x6AFA10 instead with an
// asynchronous decode, +0x44), then closes it (0x6AE040). This host instance uses the same
// decoded planes and clocks for any destination; the caller chooses where to draw its frame.
class Player {
public:
    // flags: the play flags (0x6AD7F0 / 0x6ADD70's third argument, +0x2C). 0x40 makes 0x6AF890
    // call BinkSetWillLoop(1), which only lets Bink read on past the last frame: the worker
    // still ends there. 0x10 presents the frames itself (0x4B64B0), which the host's renderer
    // does instead.
    Player(const big::Library& library, u32 bikKey, snd::Mixer* mixer = nullptr, u32 flags = 0);
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // The worker's passes this frame's time allows (0x6AF890): true when the visible frame changed
    bool update(double dt);
    const Frame* frame() const { return current_ ? &*current_ : nullptr; }
    bool finished() const { return finished_; }
    bool paused() const { return paused_; }
    void pause(bool value);
    void close();
    double time() const { return time_; }
    double duration() const { return stream_ ? stream_->duration() : 0.0; }
    u32 frameNumber() const { return frameNum_; }  // HBINK FrameNum: 1-based, 0 before the first
    u32 skipped() const { return skipped_; }       // frames skipped (BinkShouldSkip) so far
    bool willLoop() const { return willLoop_; }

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
    u32 flags_ = 0;
    u32 frameNum_ = 0;
    u32 skipped_ = 0;
    bool willLoop_ = false;
    bool paused_ = false;
    bool finished_ = false;
    bool endSeen_ = false;
};

}  // namespace bink
