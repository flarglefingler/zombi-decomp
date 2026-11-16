#pragma once

#include <limits>
#include <memory>
#include <vector>

#include "Gear/Types.h"
#include "Sound/SLib/Mixer/SLibMixer.h"
#include "Sound/SLib/Mixer/kernel.h"

namespace LyN::Sound {

// What every voice of one render block shares
struct MixerBlock {
    f32* out;          // the block's interleaved stereo output, which each voice adds to
    f32* reverbSends;  // the aux sends, interleaved stereo, which each voice adds to
    f32* echoSends;
    u32 frames;
    u32 outputRate;
    f32 stopStep;      // the gain a stopping voice loses per output frame, before the voice's own scale
};

// One voice of the mixer: a source resampled to the output rate with a windowed-sinc kernel, the two
// state-variable filters, the gains, and the sends. Only the audio thread touches a voice once the mixer
// has taken it (Mixer::render); the game thread's changes arrive as commands applied between blocks.
//
// The arithmetic is the same as the first version of the mixer's per-sample loop, operation for operation, so
// the samples are bit-identical: the blocks are processed with the voice's invariants hoisted out and the
// filter states in locals, and the 16 taps' weights are made with the same expression four lanes at a time.
class MixerVoice {
public:
    static constexpr f64 kNoEnd = std::numeric_limits<f64>::infinity();
    static constexpr u32 kBufferFrames = 2048;  // input frames kept per voice

    MixerVoice(std::shared_ptr<Source> source, f32 gainLeft, f32 gainRight, f32 delay, u32 outputRate);

    u32 id = 0;
    f32 pitch = 1;
    bool stopping = false;
    bool done = false;
    bool paused = false;
    f32 lowpassHz = 20000;
    f32 highpassHz = 0;
    f32 oneOverQ = 1;
    f32 reverbSend = 0;
    f32 echoSend = 0;
    std::vector<f32> target;  // source channel x stereo output

    u32 channels() const { return channels_; }

    // The rate change of Mixer::setPitch, as the audio thread applies it
    void applyPitch(f32 newPitch, u32 outputRate);

    // The source frames consumed so far (XAudio2's SamplesPlayed)
    f64 playedFrames() const;

    // Adds this voice's block to the block's buses (or finishes it)
    void render(const MixerBlock& block);

private:
    // Makes sure buf holds frames [floor(pos) - 7, floor(pos) + 8]. False when a stream is starved (the block
    // continues with silence).
    bool fill();
    template <u32 CH>
    void mix(const MixerBlock& block, u32 first, u32 n);

    std::shared_ptr<Source> source_;
    u32 channels_ = 1;
    u32 rate_ = 0;              // the source's sample rate
    f64 step_ = 1;              // source frames per output frame
    const MixerKernel* kernel_ = nullptr;
    std::vector<f32> buf_;      // interleaved float input frames
    u32 bufFrames_ = 0;
    f64 pos_ = 0;               // read position in buf (frames)
    f64 played_ = 0;            // source frames dropped from the front of buf so far
    f64 end_ = kNoEnd;          // buf index where the real data ends
    std::vector<i16> pcm_;      // read scratch
    std::vector<f32> gain_;     // source channel x stereo output
    std::vector<f32> scratchGain_, scratchDelta_, scratchSource_;
    std::vector<f32> low_, band_, highLow_, highBand_;
    bool started_ = false;      // delay elapsed
    f64 delayFrames_ = 0;       // output frames still to wait
};

}  // namespace LyN::Sound
