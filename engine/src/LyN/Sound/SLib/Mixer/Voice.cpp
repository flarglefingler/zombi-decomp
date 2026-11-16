#include "Sound/SLib/Mixer/Voice.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace LyN::Sound {

namespace {
// The scale of a 16-bit sample
constexpr f32 kPcmScale = 1.0f / 32768.0f;

// A stopping voice's gains fade by this scale at least (so a gain that is nearly zero still ends)
constexpr f32 kStopFloor = 1e-3f;
}  // namespace

MixerVoice::MixerVoice(std::shared_ptr<Source> source, f32 gainLeft, f32 gainRight, f32 delay, u32 outputRate) {
    channels_ = source->channels();
    rate_ = source->sampleRate();
    step_ = f64(rate_) / outputRate;
    buf_.assign(size_t(kBufferFrames) * channels_, 0.0f);
    bufFrames_ = kHalfTaps - 1;  // silence before the first frame
    pos_ = kHalfTaps - 1;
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

f64 MixerVoice::playedFrames() const { return std::max(0.0, played_ + pos_ - f64(kHalfTaps - 1)); }

bool MixerVoice::fill() {
    const i64 i = i64(pos_);
    if (i + kHalfTaps < i64(bufFrames_)) return true;
    const i64 drop = i - (kHalfTaps - 1);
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

        const u32 n = source_->read(pcm_.data(), room);
        f32* dst = buf_.data() + size_t(bufFrames_) * channels_;
        for (size_t s = 0; s < size_t(n) * channels_; s++) dst[s] = f32(pcm_[s]) * kPcmScale;
        bufFrames_ += n;
        if (n == 0) {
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
    u32 first = 0;
    if (!started_) {
        if (delayFrames_ >= block.frames) {
            delayFrames_ -= block.frames;
            return;
        }

        first = u32(delayFrames_);
        delayFrames_ = 0;
        started_ = true;
    }

    const u32 n = block.frames - first;
    switch (channels_) {
        case 1:
            mix<1>(block, first, n);
            break;
        case 2:
            mix<2>(block, first, n);
            break;
        default:
            mix<0>(block, first, n);
            break;  // the channel count is known only now
    }
}

// CH is the channel count when it is 1 or 2, whose state then lives in locals for the block; 0 reads it from
// the voice's vectors.
template <u32 CH>
void MixerVoice::mix(const MixerBlock& block, u32 first, u32 n) {
    constexpr bool fixed = CH != 0;
    const u32 ch = fixed ? CH : channels_;
    const size_t gains = size_t(ch) * 2;

    f32 gLocal[fixed ? CH * 2 : 1], dgLocal[fixed ? CH * 2 : 1], sourceLocal[fixed ? CH : 1];
    f32 lowLocal[fixed ? CH : 1], bandLocal[fixed ? CH : 1];
    f32 highLowLocal[fixed ? CH : 1], highBandLocal[fixed ? CH : 1];
    f32* const g = fixed ? gLocal : scratchGain_.data();
    f32* const dg = fixed ? dgLocal : scratchDelta_.data();
    f32* const source = fixed ? sourceLocal : scratchSource_.data();
    f32* const low = fixed ? lowLocal : low_.data();
    f32* const band = fixed ? bandLocal : band_.data();
    f32* const highLow = fixed ? highLowLocal : highLow_.data();
    f32* const highBand = fixed ? highBandLocal : highBand_.data();

    if (fixed) {
        for (u32 c = 0; c < ch; c++) {
            low[c] = low_[c];
            band[c] = band_[c];
            highLow[c] = highLow_[c];
            highBand[c] = highBand_[c];
        }
    }

    // Linear gain ramp across the block, or a quick fade out when stopping.
    for (size_t s = 0; s < gains; s++) g[s] = gain_[s];
    for (size_t s = 0; s < gains; s++) dg[s] = n ? (target[s] - gain_[s]) / f32(n) : 0.0f;
    const f32* const startGain = gain_.data();

    // XAUDIO2_FILTER_PARAMETERS uses 2 sin(pi * cutoff / sampleRate), clamped to 1.
    // At 1 the low-pass filter is bypassed (XAudio2's documented setting).
    const f32 filterF = std::min(1.0f, 2.0f * std::sin(f32(M_PI) * lowpassHz / block.outputRate));
    const f32 highF = std::min(1.0f, 2.0f * std::sin(f32(M_PI) * highpassHz / block.outputRate));
    const bool lowpass = filterF < 1.0f;
    const bool highpass = highpassHz > 0;
    const f32 lowDenominator = 1.0f + filterF * filterF;
    const f32 highDenominator = 1.0f + highF * highF;
    const f32 lowDamping = filterF + oneOverQ;
    const f32 highDamping = highF + oneOverQ;
    const bool fading = stopping;
    const bool sendsReverb = reverbSend > 0;
    const bool sendsEcho = echoSend > 0;
    const f32 reverbGain = reverbSend;
    const f32 echoGain = echoSend;
    const f32 stopStep = block.stopStep;
    const f32* const rows = kernel_->rows.data();
    const f64 step = step_;

    f32* o = block.out + size_t(first) * 2;
    for (u32 f = 0; f < n; f++, o += 2) {
        if (pos_ >= end_) {
            done = true;
            break;
        }

        if (!fill()) break;  // starved stream: silence for the rest of the block
        if (pos_ >= end_) {
            done = true;
            break;
        }

        const i64 i = i64(pos_);
        const f64 frac = (pos_ - f64(i)) * kPhases;
        const int p = std::min(int(frac), kPhases - 1);
        const f32 t = f32(frac - p);
        const f32* r0 = rows + size_t(p) * kTaps;
        const f32* r1 = r0 + kTaps;
        const f32* in = buf_.data() + size_t(i - (kHalfTaps - 1)) * ch;

        // The 16 weights: the table's two rows blended by the phase's remainder
        f32 h[kTaps];
        for (int k = 0; k < kTaps; k++) h[k] = r0[k] + (r1[k] - r0[k]) * t;

        // Each channel's sum runs over the taps in order
        for (u32 c = 0; c < ch; c++) {
            f32 sum = 0.0f;
            for (int k = 0; k < kTaps; k++) sum += in[size_t(k) * ch + c] * h[k];
            source[c] = sum;
        }

        if (lowpass) {
            for (u32 c = 0; c < ch; c++) {
                // Solve XAudio2's state-variable filter equations for this sample. The
                // low/band states are kept per source channel across render blocks.
                const f32 high = (source[c] - low[c] - lowDamping * band[c]) / lowDenominator;
                band[c] += filterF * high;
                low[c] += filterF * band[c];
                source[c] = low[c];
            }
        } else {
            for (u32 c = 0; c < ch; c++) {
                low[c] = source[c];
                band[c] = 0.0f;
            }
        }

        if (highpass) {
            for (u32 c = 0; c < ch; c++) {
                const f32 high = (source[c] - highLow[c] - highDamping * highBand[c]) / highDenominator;
                highBand[c] += highF * high;
                highLow[c] += highF * highBand[c];
                source[c] = high;
            }
        } else {
            for (u32 c = 0; c < ch; c++) {
                highLow[c] = source[c];
                highBand[c] = 0.0f;
            }
        }

        if (fading) {
            for (size_t s = 0; s < gains; s++)
                g[s] = std::max(0.0f, g[s] - stopStep * std::max(startGain[s], kStopFloor));
        } else {
            for (size_t s = 0; s < gains; s++) g[s] += dg[s];
        }

        f32 reverb[2]{};
        for (u32 c = 0; c < ch; c++) {
            o[0] += source[c] * g[size_t(c) * 2];
            o[1] += source[c] * g[size_t(c) * 2 + 1];
            if (ch == 1)
                reverb[0] = reverb[1] = source[c];
            else
                reverb[c & 1] += source[c];
        }

        const size_t dst = size_t(first + f) * 2;
        if (sendsReverb) {
            block.reverbSends[dst] += reverb[0] * reverbGain;
            block.reverbSends[dst + 1] += reverb[1] * reverbGain;
        }

        if (sendsEcho) {
            block.echoSends[dst] += reverb[0] * echoGain;
            block.echoSends[dst + 1] += reverb[1] * echoGain;
        }

        pos_ += step;
        if (fading && std::all_of(g, g + gains, [](f32 value) { return value <= 0; })) {
            done = true;
            break;
        }
    }

    if (fixed) {
        for (u32 c = 0; c < ch; c++) {
            low_[c] = low[c];
            band_[c] = band[c];
            highLow_[c] = highLow[c];
            highBand_[c] = highBand[c];
        }
    }

    if (stopping) {
        for (size_t s = 0; s < gains; s++) gain_[s] = g[s];
    } else {
        gain_ = target;
    }

    if (stopping && std::all_of(gain_.begin(), gain_.end(), [](f32 value) { return value <= 0; })) done = true;
}

}  // namespace LyN::Sound
