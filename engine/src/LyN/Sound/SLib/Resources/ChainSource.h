#pragma once

#include <array>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <utility>

#include "Sound/SLib/Mixer/SLibMixer.h"
#include "Gear/Types.h"

// The two small pieces SLib's mixer reads while a set plays.
//   ChainSource   the one audio source of a set in play mode 2 or 3: its files and silences queued back to back
//                 (0x5E2250 / 0x5E2BC0), read by the audio thread without a gap.
//   SignalTracks  the 16 signal tracks a signal insert raises while its set plays; the gamecode tests them
//                 through Test_SoundSignal (0x1002EAC0).
// Was: ChainSource.h (ChainSource), SignalTracks.h (SignalTracks).
// Specified in docs/formats/sound.md.

namespace LyN::Sound {

// The one voice of a set in play mode 2 or 3 (a chain, 0x5E2250 / 0x5E2BC0). SLib queues the whole
// run of files and blanks (intro, loop region, outro) as buffers on a single XAudio2 voice (the file
// instance's vt+0x7C, 0x5E7BC0), so one file ends in the next one's first sample. ChainSource is that
// queue: a Source that reads its segments one after the other inside one read, without a gap.
//
// The game thread pushes the segments (a few ahead of the playhead, snd::System::chainFeed) and
// changes the queue at a stop; the audio thread reads. A segment is a file's wave, or silence (an empty
// slot's blank, 0x5C7EC0, and a file's start delay).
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
    u32 channels_;
    u32 rate_;
    std::deque<Segment> queue_;
    Segment playing_;
    bool has_ = false;  // playing_ holds a segment
    bool sealed_ = false;
};

// SLib's signal tracks (the manager `DAT_00D9C8F0`, 0x220 bytes made by 0x5D3570: 16 tracks of 0x20
// bytes, each a map from a signal id to a use count, and a registry of the owners already counted).
// A set whose resource carries a signal insert (type 29, class 0xC8DA10) raises its signal on the
// insert's tracks while it plays: the insert's start event (4) adds (0x5F6DA0 -> 0x5D3130), its end
// event (5) removes (0x5D32D0). The gamecode asks whether a signal is raised through
// slib::ai vt+0x154 (0xC32380 -> 0x5D35F0), which `Test_SoundSignal` (0x1002EAC0) calls.
class SignalTracks {
public:
    static constexpr u32 kTrackCount = 16;

    // An owner is one signal insert of one playing set: (the set instance's address, the insert's index).
    using Owner = std::pair<const void*, size_t>;

    // 0x5D3130: an owner already registered adds nothing; else its id is raised (counted) on every track
    // of the mask
    void add(Owner owner, u32 trackMask, u32 id);

    // 0x5D32D0: a registered owner leaves, and each of the mask's tracks counts one less for the id
    // (the id leaves a track at 0)
    void remove(Owner owner, u32 trackMask, u32 id);

    // 0x5D35F0: with an id, whether any track of the mask has it raised; with id 0, whether any track
    // of the mask holds a signal at all
    bool test(u32 trackMask, u32 id) const;

    // 0x5D35A0 and 0x5D3570: the manager destroyed and made again (SLib's reset)
    void clear();

private:
    std::array<std::map<u32, i32>, kTrackCount> tracks_;
    std::set<Owner> owners_;
};

}  // namespace LyN::Sound
