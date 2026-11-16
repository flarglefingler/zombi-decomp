#pragma once

#include <deque>
#include <limits>
#include <memory>

#include "BigFile/Archive.h"
#include "Bink/BinkStream.h"
#include "Sound/SLib/Mixer/SLibMixer.h"

// The binkw32.dll calls the exe makes (Bink 1: BinkOpen, BinkDoFrame, BinkNextFrame, BinkWait,
// BinkShouldSkip, BinkSetWillLoop, BinkPause, BinkClose; the sound tracks 0x6AED50 routes), over
// the host's decoder (Bink/BinkStream.h, FFmpeg). [I, T111] The host streams the clip: it decodes up to
// a quarter-second ahead of the clip's clock, which the caller advances (binkAdvance) where
// Bink keeps its own timer, and it knows the frame count once it has decoded the last frame.
namespace LyN::Bink {

// HBINK: the fields the worker reads, and the host's decoding state
struct Bink {
    u32 Width = 0;
    u32 Height = 0;
    u32 Frames = std::numeric_limits<u32>::max();  // the frame count, once the decoder reached it
    u32 FrameNum = 1;                              // 1-based: the frame BinkDoFrame decodes
    bool willLoop = false;

    // The host's
    class AudioSource;
    std::unique_ptr<Stream> stream;
    std::deque<Frame> decoded;       // decoded ahead, from frame FrameNum + 1 once one is shown
    std::unique_ptr<Frame> current;  // BinkDoFrame's frame buffers
    std::shared_ptr<AudioSource> audio;
    LyN::Sound::Mixer* mixer = nullptr;
    LyN::Sound::Mixer::VoiceId voice = 0;
    double time = 0;                 // the clip's clock
    u32 decodedCount = 0;
    bool endSeen = false;
};

// BinkOpen (0x6AED50): the clip of that key from the user's data; its first sound track to the
// mixer's left and right outputs, as 0x6AED50's BinkSetSoundTrack / BinkSetSpeakerVolumes route
// track 0 (no shipped clip has tracks 1-3)
std::unique_ptr<Bink> BinkOpen(const LyN::BigFile::Library& library, u32 key, LyN::Sound::Mixer* mixer);

// BinkClose (0x6AE040)
void BinkClose(Bink& bink);

// [I, T111] The clip's clock advanced by `dt` and the frames and sound decoded ahead of it
void binkAdvance(Bink& bink, double dt);

// Lets Bink read on past the last frame (the worker still ends there)
void BinkSetWillLoop(Bink& bink, bool loop);

// Decodes frame FrameNum into the frame buffers
void BinkDoFrame(Bink& bink);

// Moves on to the next frame
void BinkNextFrame(Bink& bink);

// True while it's too early to move on: the next frame's time hasn't come, or for the last frame
// the clip's end
bool BinkWait(const Bink& bink);

// True when the next frame's time has already come: the current one is late
bool BinkShouldSkip(const Bink& bink);

// BinkPause (0x6AF270): the sound paused with the frames
void BinkPause(Bink& bink, bool pause);

}  // namespace LyN::Bink
