#include "Sound/SLib/Mixer/Voice.h"

#include <algorithm>
#include <cmath>
#include <cstring>

// Voice (source): the mixer voice's construction, its pitch, its input buffer and its per-block mix.
//  - the constructor builds the voice's buffers whole (the audio thread never grows them) and picks the kernel;
//  - applyPitch is SLib's per-voice frequency, in whole Hz; playedFrames is XAudio2's SamplesPlayed;
//  - fill keeps the input buffer holding the frames the 16 taps need, reading the source as it goes;
//  - render decides whether the voice runs this block (stopped, paused, not ready, delayed) and calls mix;
//  - mix is the per-sample loop: the 16 taps' weights, each channel's sum over the taps in order, the low and
//    high pass filters, the gain ramp (or the stop fade) and the sends. It is one routine of one fixed order of float
//    operations (docs/formats/sound.md, the mixer), so it stays whole.
// The voice's thread rules are in Sound/SLib/Mixer/Voice.h.

namespace LyN::Sound {

namespace {
// The scale of a 16-bit sample
constexpr f32 kPcmScale = 1.0f / 32768.0f;

// A stopping voice's gains fade by this scale at least (so a gain that is nearly zero still ends)
constexpr f32 kStopFloor = 1e-3f;

// The input frames kept before the read position: the kernel's left half without the tap at the position itself
// (the buffer starts with this many frames of silence, and the played-frame count starts after them)
constexpr int kHistoryFrames = kHalfTaps - 1;
}  // namespace

MixerVoice::MixerVoice(std::shared_ptr<Source> source, f32 gainLeft, f32 gainRight, f32 delay, u32 outputRate) {
    channels_ = source->channels();
    rate_ = source->sampleRate();
    step_ = f64(rate_) / outputRate;
    buf_.assign(size_t(kBufferFrames) * channels_, 0.0f);
    bufFrames_ = kHistoryFrames;  // silence before the first frame
    pos_ = kHistoryFrames;
    source_ = std::move(source);
    pcm_.assign(size_t(kBufferFrames) * channels_, 0);  // the read scratch, whole, so the audio thread never grows it
    gain_.assign(size_t(channels_) * 2, 0);
    target.assign(size_t(channels_) * 2, 0);
    scratchGain_.assign(size_t(channels_) * 2, 0);
    scratchDelta_.assign(size_t(channels_) * 2, 0);
    scratchSource_.assign(channels_, 0);
    low_.assign(channels_, 0);
    band_.assign(channels_, 0);
    highLow_.assign(channels_, 0);
    highBand_.assign(channels_, 0);

    // Source channel c goes to output side c % 2 (mono goes to both)
    if (channels_ == 1) {
        gain_[0] = target[0] = gainLeft;
        gain_[1] = target[1] = gainRight;
    } else {
        for (u32 c = 0; c < channels_; c++)
            gain_[size_t(c) * 2 + (c & 1)] = target[size_t(c) * 2 + (c & 1)] = (c & 1) ? gainRight : gainLeft;
    }

    delayFrames_ = std::max(0.0, f64(delay) * outputRate);
    kernel_ = &mixerKernelForStep(step_);
}

void MixerVoice::applyPitch(f32 newPitch, u32 outputRate) {
    if (pitch == newPitch) return;

    pitch = newPitch;

    // The voice's frequency in whole Hz, like SLib's (+0x12C).
    const f64 hz = std::floor(f64(rate_) * pitch + 0.5);
    step_ = std::max(1.0, hz) / outputRate;
    kernel_ = &mixerKernelForStep(step_);
}

f64 MixerVoice::playedFrames() const { return std::max(0.0, played_ + pos_ - f64(kHistoryFrames)); }

bool MixerVoice::fill() {
    const i64 wholeFrame = i64(pos_);
    if (wholeFrame + kHalfTaps < i64(bufFrames_)) return true;

    // Frames before the taps' reach are dropped from the front
    const i64 drop = wholeFrame - kHistoryFrames;
    if (drop > 0) {
        std::memmove(buf_.data(), buf_.data() + size_t(drop) * channels_,
                     size_t(bufFrames_ - drop) * channels_ * sizeof(f32));
        bufFrames_ -= u32(drop);
        played_ += f64(drop);
        pos_ -= f64(drop);
        end_ -= f64(drop);
    }

    while (i64(pos_) + kHalfTaps >= i64(bufFrames_)) {
        const u32 room = kBufferFrames - bufFrames_;
        if (end_ != kNoEnd) {  // past the end: pad with silence for the filter tail
            std::fill_n(buf_.data() + size_t(bufFrames_) * channels_, size_t(room) * channels_, 0.0f);
            bufFrames_ += room;
            break;
        }

        const u32 framesRead = source_->read(pcm_.data(), room);
        f32* destination = buf_.data() + size_t(bufFrames_) * channels_;
        for (size_t s = 0; s < size_t(framesRead) * channels_; s++) {
            destination[s] = f32(pcm_[s]) * kPcmScale;
        }

        bufFrames_ += framesRead;
        if (framesRead == 0) {
            if (!source_->ended()) return false;

            end_ = f64(bufFrames_);
        }
    }

    return true;
}

void MixerVoice::render(const MixerBlock& block) {
    if (done) return;

    if (stopping && (!started_ || paused)) {
        done = true;
        return;
    }

    if (paused) return;
    if (!source_->ready()) return;

    // The delay counts down in output frames once the source is ready; a voice that starts inside the block
    // mixes from its first frame on
    u32 firstFrame = 0;
    if (!started_) {
        if (delayFrames_ >= block.frames) {
            delayFrames_ -= block.frames;
            return;
        }

        firstFrame = u32(delayFrames_);
        delayFrames_ = 0;
        started_ = true;
    }

    const u32 frameCount = block.frames - firstFrame;
    switch (channels_) {
        case 1:
            mix<1>(block, firstFrame, frameCount);
            break;
        case 2:
            mix<2>(block, firstFrame, frameCount);
            break;
        default:
            mix<0>(block, firstFrame, frameCount);
            break;  // the channel count is known only now
    }
}

// CH is the channel count when it is 1 or 2, whose state then lives in locals for the block; 0 reads it from
// the voice's vectors.
template <u32 CH>
void MixerVoice::mix(const MixerBlock& block, u32 firstFrame, u32 frameCount) {
    constexpr bool channelsKnown = CH != 0;
    const u32 channelCount = channelsKnown ? CH : channels_;
    const size_t gainCount = size_t(channelCount) * 2;

    // The block's working state: in locals when the channel count is known (1 or 2), else the voice's scratch
    f32 gainLocal[channelsKnown ? CH * 2 : 1];
    f32 gainDeltaLocal[channelsKnown ? CH * 2 : 1];
    f32 sampleLocal[channelsKnown ? CH : 1];
    f32 lowLocal[channelsKnown ? CH : 1];
    f32 bandLocal[channelsKnown ? CH : 1];
    f32 highLowLocal[channelsKnown ? CH : 1];
    f32 highBandLocal[channelsKnown ? CH : 1];
    f32* const gain = channelsKnown ? gainLocal : scratchGain_.data();
    f32* const gainDelta = channelsKnown ? gainDeltaLocal : scratchDelta_.data();
    f32* const sample = channelsKnown ? sampleLocal : scratchSource_.data();
    f32* const low = channelsKnown ? lowLocal : low_.data();
    f32* const band = channelsKnown ? bandLocal : band_.data();
    f32* const highLow = channelsKnown ? highLowLocal : highLow_.data();
    f32* const highBand = channelsKnown ? highBandLocal : highBand_.data();

    // The filters' states per source channel are kept across blocks; the locals take them for this one
    if (channelsKnown) {
        for (u32 c = 0; c < channelCount; c++) {
            low[c] = low_[c];
            band[c] = band_[c];
            highLow[c] = highLow_[c];
            highBand[c] = highBand_[c];
        }
    }

    // Linear gain ramp across the block, or a quick fade out when stopping.
    for (size_t s = 0; s < gainCount; s++) {
        gain[s] = gain_[s];
    }

    for (size_t s = 0; s < gainCount; s++) {
        gainDelta[s] = frameCount ? (target[s] - gain_[s]) / f32(frameCount) : 0.0f;
    }

    const f32* const startGain = gain_.data();

    // XAUDIO2_FILTER_PARAMETERS uses 2 sin(pi * cutoff / sampleRate), clamped to 1.
    // At 1 the low-pass filter is bypassed (XAudio2's documented setting).
    const f32 lowCoefficient = std::min(1.0f, 2.0f * std::sin(f32(M_PI) * lowpassHz / block.outputRate));
    const f32 highCoefficient = std::min(1.0f, 2.0f * std::sin(f32(M_PI) * highpassHz / block.outputRate));
    const bool lowpass = lowCoefficient < 1.0f;
    const bool highpass = highpassHz > 0;
    const f32 lowDenominator = 1.0f + lowCoefficient * lowCoefficient;
    const f32 highDenominator = 1.0f + highCoefficient * highCoefficient;
    const f32 lowDamping = lowCoefficient + oneOverQ;
    const f32 highDamping = highCoefficient + oneOverQ;
    const bool fading = stopping;
    const bool sendsReverb = reverbSend > 0;
    const bool sendsEcho = echoSend > 0;
    const f32 reverbGain = reverbSend;
    const f32 echoGain = echoSend;
    const f32 stopStep = block.stopStep;
    const f32* const rows = kernel_->rows.data();
    const f64 step = step_;

    f32* out = block.out + size_t(firstFrame) * 2;
    for (u32 frame = 0; frame < frameCount; frame++, out += 2) {
        if (pos_ >= end_) {
            done = true;
            break;
        }

        if (!fill()) break;  // starved stream: silence for the rest of the block

        if (pos_ >= end_) {
            done = true;
            break;
        }

        // The kernel's two rows around the read position's phase, and the remainder between them
        const i64 wholeFrame = i64(pos_);
        const f64 phasePosition = (pos_ - f64(wholeFrame)) * kPhases;
        const int phase = std::min(int(phasePosition), kPhases - 1);
        const f32 t = f32(phasePosition - phase);
        const f32* rowBelow = rows + size_t(phase) * kTaps;
        const f32* rowAbove = rowBelow + kTaps;
        const f32* input = buf_.data() + size_t(wholeFrame - kHistoryFrames) * channelCount;

        // The 16 weights: the table's two rows blended by the phase's remainder
        f32 weights[kTaps];
        for (int k = 0; k < kTaps; k++) {
            weights[k] = rowBelow[k] + (rowAbove[k] - rowBelow[k]) * t;
        }

        // Each channel's sum runs over the taps in order
        for (u32 c = 0; c < channelCount; c++) {
            f32 sum = 0.0f;
            for (int k = 0; k < kTaps; k++) {
                sum += input[size_t(k) * channelCount + c] * weights[k];
            }

            sample[c] = sum;
        }

        if (lowpass) {
            for (u32 c = 0; c < channelCount; c++) {
                // Solve XAudio2's state-variable filter equations for this sample. The
                // low/band states are kept per source channel across render blocks.
                const f32 high = (sample[c] - low[c] - lowDamping * band[c]) / lowDenominator;
                band[c] += lowCoefficient * high;
                low[c] += lowCoefficient * band[c];
                sample[c] = low[c];
            }
        } else {
            for (u32 c = 0; c < channelCount; c++) {
                low[c] = sample[c];
                band[c] = 0.0f;
            }
        }

        if (highpass) {
            for (u32 c = 0; c < channelCount; c++) {
                const f32 high = (sample[c] - highLow[c] - highDamping * highBand[c]) / highDenominator;
                highBand[c] += highCoefficient * high;
                highLow[c] += highCoefficient * highBand[c];
                sample[c] = high;
            }
        } else {
            for (u32 c = 0; c < channelCount; c++) {
                highLow[c] = sample[c];
                highBand[c] = 0.0f;
            }
        }

        // The gains ramp to the target, or fade out when the voice is stopping
        if (fading) {
            for (size_t s = 0; s < gainCount; s++) {
                gain[s] = std::max(0.0f, gain[s] - stopStep * std::max(startGain[s], kStopFloor));
            }
        } else {
            for (size_t s = 0; s < gainCount; s++) {
                gain[s] += gainDelta[s];
            }
        }

        // The frame goes to the output through each channel's gain pair; the sends take the sides summed (mono
        // feeds both sides)
        f32 sends[2]{};
        for (u32 c = 0; c < channelCount; c++) {
            out[0] += sample[c] * gain[size_t(c) * 2];
            out[1] += sample[c] * gain[size_t(c) * 2 + 1];
            if (channelCount == 1)
                sends[0] = sends[1] = sample[c];
            else
                sends[c & 1] += sample[c];
        }

        const size_t sendIndex = size_t(firstFrame + frame) * 2;
        if (sendsReverb) {
            block.reverbSends[sendIndex] += sends[0] * reverbGain;
            block.reverbSends[sendIndex + 1] += sends[1] * reverbGain;
        }

        if (sendsEcho) {
            block.echoSends[sendIndex] += sends[0] * echoGain;
            block.echoSends[sendIndex + 1] += sends[1] * echoGain;
        }

        pos_ += step;
        if (fading && std::all_of(gain, gain + gainCount, [](f32 value) { return value <= 0; })) {
            done = true;
            break;
        }
    }

    // The filters' states go back to the voice
    if (channelsKnown) {
        for (u32 c = 0; c < channelCount; c++) {
            low_[c] = low[c];
            band_[c] = band[c];
            highLow_[c] = highLow[c];
            highBand_[c] = highBand[c];
        }
    }

    if (stopping) {
        for (size_t s = 0; s < gainCount; s++) {
            gain_[s] = gain[s];
        }
    } else {
        gain_ = target;
    }

    if (stopping && std::all_of(gain_.begin(), gain_.end(), [](f32 value) { return value <= 0; })) done = true;
}

}  // namespace LyN::Sound
