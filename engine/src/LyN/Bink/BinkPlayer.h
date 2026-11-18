#pragma once

#include <memory>

#include "BigFile/Archive.h"
#include "Bink/Binkw32.h"
#include "Gear/Types.h"
#include "Sound/SLib/Mixer/SLibMixer.h"

// The clip player: one Bink clip from the user's data, played over the host clock (Player).
// Docs: docs/formats/video.md, docs/deviations.md T111.

namespace LyN::Bink {

// bink::BinkPlayerInterface / BinkPlayer in ZOMBI.exe. Its "BinkLyN" thread (0x6AF4A0) opens the
// clip (0x6AED50) and runs the frame worker 0x6AF890 until it returns 0 (0x6AFA10 instead with an
// asynchronous decode, +0x44), then closes it (0x6AE040). The worker's passes run here over the
// binkw32 calls (Bink/Binkw32.h) for each update's time. This host instance uses the same decoded
// planes and clocks for any destination; the caller chooses where to draw its frame.
class Player {
public:
    // flags: the play flags (0x6AD7F0 / 0x6ADD70's third argument, +0x2C). 0x40 makes 0x6AF890
    // call BinkSetWillLoop(1), which only lets Bink read on past the last frame: the worker
    // still ends there. 0x10 presents the frames itself (0x4B64B0), which the host's renderer
    // does instead.
    Player(const LyN::BigFile::Library& library, u32 bikKey, LyN::Sound::Mixer* mixer = nullptr, u32 flags = 0);
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    // The worker's passes this frame's time allows (0x6AF890): true when the visible frame changed
    bool update(double dt);
    const Frame* frame() const { return bink_->current.get(); }
    bool finished() const { return finished_; }
    bool paused() const { return paused_; }
    void pause(bool value);
    void close();
    double time() const { return bink_->time; }
    double duration() const { return bink_->stream ? bink_->stream->duration() : 0.0; }
    u32 frameNumber() const { return bink_->FrameNum; }  // HBINK FrameNum: 1-based
    u32 skipped() const { return skipped_; }             // frames skipped (BinkShouldSkip) so far
    bool willLoop() const { return bink_->willLoop; }

private:
    void pass();

    std::unique_ptr<Bink> bink_;
    u32 flags_ = 0;
    u32 skipped_ = 0;
    bool started_ = false;
    bool paused_ = false;
    bool finished_ = false;
};

}  // namespace LyN::Bink
