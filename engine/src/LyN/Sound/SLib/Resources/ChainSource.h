#pragma once

#include <deque>
#include <memory>
#include <mutex>

#include "Sound/SLib/Mixer/SLibMixer.h"

// The one voice of a set in play mode 2 or 3 (a chain, 0x5E2250 / 0x5E2BC0). SLib queues the whole
// run of files and blanks (intro, loop region, outro) as buffers on a single XAudio2 voice (the file
// instance's vt+0x7C, 0x5E7BC0), so one file ends in the next one's first sample. ChainSource is that
// queue: a Source that reads its segments one after the other inside one read, without a gap.
//
// The game thread pushes the segments (a few ahead of the playhead, snd::System::chainFeed) and
// changes the queue at a stop; the audio thread reads. A segment is a file's wave, or silence (an empty
// slot's blank, 0x5C7EC0, and a file's start delay).
namespace LyN::Sound {

class ChainSource final : public Source {
public:
    ChainSource(u32 channels, u32 sampleRate) : channels_(channels), rate_(sampleRate) {}

    // Game thread. A file (the wave's source, from the Streamer), its slot in the set.
    void push(std::shared_ptr<Source> wave, u32 slot);

    // A blank or a delay: `frames` frames of silence, belonging to a slot.
    void pushSilence(u64 frames, u32 slot);

    // XAudio2's FlushSourceBuffers (0x5E7D20 at a stop): what's queued after the segment playing is
    // dropped; the playing one goes on to its end
    void flush();

    // The voice stopped (vt+8) and started again with what's pushed next (vt+4): everything dropped,
    // the playing segment too
    void cut();

    // Nothing more will be pushed: the chain ends once its segments are read
    void seal();

    // Segments queued behind the playing one
    size_t queued() const;

    // The slot of the segment the playhead is in (SamplesPlayed against the queue's nodes, 0x5C8950),
    // -1 when there's none
    i32 playingSlot() const;

    // Audio thread
    u32 channels() const override { return channels_; }
    u32 sampleRate() const override { return rate_; }
    bool ready() const override;
    u32 read(i16* dst, u32 frames) override;
    bool ended() const override;

private:
    struct Segment {
        std::shared_ptr<Source> wave;  // null: silence
        u64 silence = 0;               // frames left
        u32 slot = 0;
    };

    bool advance();  // makes the front of the queue the playing segment; false when there's none

    mutable std::mutex mutex_;
    u32 channels_, rate_;
    std::deque<Segment> queue_;
    Segment playing_;
    bool has_ = false;     // playing_ holds a segment
    bool sealed_ = false;
};

}  // namespace LyN::Sound
