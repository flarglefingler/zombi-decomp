#pragma once

#include <cstdint>
#include <deque>
#include <limits>
#include <memory>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Types.h"
#include "Sound/SLib/Mixer/SLibMixer.h"

// The Bink call layer: the binkw32.dll functions the exe calls (BinkOpen, BinkDoFrame, BinkNextFrame, BinkWait,
// BinkShouldSkip, BinkSetWillLoop, BinkPause, BinkClose), answered by the host's own decoder.
//   Frame, AudioChunk   one decoded video frame (its Y, U, V and alpha planes) and one block of decoded sound
//   Stream              the codec: a Bink 1 clip read from an archive or memory and decoded through FFmpeg, frame by frame
//   Bink                the exe's HBINK handle: the fields the frame worker (0x6AF890) reads, plus the host's
//                       decoding state, and the `Bink*` functions that work on it
// Was: Binkw32.h / Binkw32.cpp (Bink), BinkStream.h / BinkStream.cpp (Frame, AudioChunk, Stream).
// Docs: docs/formats/video.md, docs/deviations.md T111 (the host decodes ahead of the clip's clock).

namespace LyN::Bink {

// Decoded planes from one Bink frame. The PC player registers four Bink frame buffers
// (0x6AED50 -> BinkGetFrameBuffersInfo/BinkRegisterFrameBuffers); this keeps the planes
// separate until the render path consumes them.
struct Frame {
    u32 width = 0;
    u32 height = 0;
    double time = 0;  // the frame's stream timestamp, in seconds
    std::vector<u8> y;  // luma, width x height
    std::vector<u8> u;  // chroma, half the width and height
    std::vector<u8> v;  // chroma, half the width and height
    std::vector<u8> a;  // alpha, width x height; empty when the clip has none
};

struct AudioChunk {
    u32 sampleRate = 0;
    u32 channels = 0;
    std::vector<i16> samples;  // interleaved: all channels of one sample, then the next sample
};

// The codec behind the exe's BinkOpen/DoFrame/NextFrame/Wait/Close call layer
// (0x6AED50, 0x6AF890, 0x6AFA10, 0x6AE040). Input is read from the user's BFZ data at
// run time; neither encoded nor decoded game content is written to disk.
class Stream {
public:
    explicit Stream(std::vector<u8> encoded);
    // The library owning the archive must outlive playback.
    explicit Stream(LyN::BigFile::Library::Location clip);
    ~Stream();
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;

    bool nextFrame(Frame& out);
    std::vector<AudioChunk> takeAudio();
    bool seek(double seconds);  // BinkGoto: 0x97D310
    double duration() const;
    u32 width() const;
    u32 height() const;
    double frameRate() const;
    u32 audioSampleRate() const;
    u32 audioChannels() const;
    u32 audioTrackCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The binkw32.dll calls the exe makes (Bink 1: BinkOpen, BinkDoFrame, BinkNextFrame, BinkWait,
// BinkShouldSkip, BinkSetWillLoop, BinkPause, BinkClose; the sound tracks 0x6AED50 routes), over
// the host's decoder (Bink/Binkw32.h, FFmpeg). [I, T111] The host streams the clip: it decodes up to
// a quarter-second ahead of the clip's clock, which the caller advances (binkAdvance) where
// Bink keeps its own timer, and it knows the frame count once it has decoded the last frame.
// HBINK: the fields the worker reads, and the host's decoding state
struct Bink {
    u32 Width = 0;
    u32 Height = 0;
    u32 Frames = std::numeric_limits<u32>::max();  // the frame count, once the decoder reached it
    u32 FrameNum = 1;                              // 1-based: the frame BinkDoFrame decodes
    bool willLoop = false;

    // The host's decoding state
    class AudioSource;
    std::unique_ptr<Stream> stream;
    std::deque<Frame> decoded;        // decoded ahead, from frame FrameNum + 1 once one is shown
    std::unique_ptr<Frame> current;   // BinkDoFrame's frame buffers
    std::shared_ptr<AudioSource> audio;
    LyN::Sound::Mixer* mixer = nullptr;
    LyN::Sound::Mixer::VoiceId voice = 0;
    double time = 0;  // the clip's clock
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
