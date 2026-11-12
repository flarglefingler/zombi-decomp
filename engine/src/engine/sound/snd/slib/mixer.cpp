#include "snd/slib/mixer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace snd {

namespace {
constexpr int kHalfTaps = 8;              // zero crossings each side
constexpr int kTaps = 2 * kHalfTaps;      // input frames per output frame
constexpr int kPhases = 128;              // table rows; linear interpolation between rows
constexpr u32 kBufferFrames = 2048;       // input frames kept per voice
constexpr f32 kStopSeconds = 0.006f;      // de-click ramp when a voice is cut
constexpr f64 kNoEnd = std::numeric_limits<f64>::infinity();
}  // namespace

// Windowed-sinc interpolation kernel (Blackman window), one row per fractional phase. Each
// row is normalised to unit DC gain. For a source at the output rate the phase stays 0 and
// the kernel is the identity.
struct Mixer::Kernel {
    f32 cutoff = 1;  // relative to the source's Nyquist frequency
    std::vector<f32> rows;  // (kPhases + 1) x kTaps

    explicit Kernel(f32 fc) : cutoff(fc), rows(size_t(kPhases + 1) * kTaps) {
        for (int p = 0; p <= kPhases; p++) {
            const f64 frac = f64(p) / kPhases;
            f64 sum = 0;
            f32* row = &rows[size_t(p) * kTaps];
            for (int k = 0; k < kTaps; k++) {
                const f64 x = f64(k - (kHalfTaps - 1)) - frac;  // distance from the output point
                const f64 t = x / kHalfTaps;
                f64 h = 0;
                if (std::fabs(t) < 1) {
                    const f64 a = M_PI * x * fc;
                    const f64 sinc = std::fabs(a) < 1e-9 ? 1.0 : std::sin(a) / a;
                    const f64 w = 0.42 + 0.5 * std::cos(M_PI * t) + 0.08 * std::cos(2 * M_PI * t);
                    h = fc * sinc * w;
                }
                row[k] = f32(h);
                sum += h;
            }
            for (int k = 0; k < kTaps; k++) row[k] = f32(row[k] / sum);
        }
    }
};

struct Mixer::Voice {
    VoiceId id = 0;
    std::shared_ptr<Source> source;
    u32 channels = 1;
    u32 rate = 0;              // the source's sample rate
    f32 pitch = 1;
    f64 step = 1;              // source frames per output frame
    const Kernel* kernel = nullptr;
    std::vector<f32> buf;      // interleaved float input frames
    u32 bufFrames = 0;
    f64 pos = 0;               // read position in buf (frames)
    f64 played = 0;            // source frames dropped from the front of buf so far
    f64 end = kNoEnd;          // buf index where the real data ends
    std::vector<i16> pcm;      // read scratch
    std::vector<f32> gain;    // source channel × stereo output
    std::vector<f32> target;
    std::vector<f32> scratchGain, scratchDelta, scratchSource;
    f32 lowpassHz = 20000;
    f32 highpassHz = 0;
    f32 oneOverQ = 1;
    std::vector<f32> low, band, highLow, highBand;
    f32 reverbSend = 0;
    f32 echoSend = 0;
    bool started = false;      // delay elapsed
    f64 delayFrames = 0;       // output frames still to wait
    bool stopping = false;
    bool done = false;
    bool paused = false;

    // Makes sure buf holds frames [floor(pos) - 7, floor(pos) + 8]. False when a stream is
    // starved (the block continues with silence).
    bool fill() {
        const i64 i = i64(pos);
        if (i + kHalfTaps < i64(bufFrames)) return true;
        const i64 drop = i - (kHalfTaps - 1);
        if (drop > 0) {
            std::memmove(buf.data(), buf.data() + size_t(drop) * channels, size_t(bufFrames - drop) * channels * sizeof(f32));
            bufFrames -= u32(drop);
            played += f64(drop);
            pos -= f64(drop);
            end -= f64(drop);
        }
        while (i64(pos) + kHalfTaps >= i64(bufFrames)) {
            const u32 room = kBufferFrames - bufFrames;
            if (end != kNoEnd) {  // past the end: pad with silence for the filter tail
                std::fill_n(buf.data() + size_t(bufFrames) * channels, size_t(room) * channels, 0.0f);
                bufFrames += room;
                break;
            }
            pcm.resize(size_t(room) * channels);
            const u32 n = source->read(pcm.data(), room);
            f32* dst = buf.data() + size_t(bufFrames) * channels;
            for (size_t s = 0; s < size_t(n) * channels; s++) dst[s] = f32(pcm[s]) * (1.0f / 32768.0f);
            bufFrames += n;
            if (n == 0) {
                if (!source->ended()) return false;
                end = f64(bufFrames);
            }
        }
        return true;
    }
};

Mixer::Mixer(u32 outputRate) : outputRate_(outputRate), reverb_(outputRate), echo_(outputRate) {}
Mixer::~Mixer() = default;

const Mixer::Kernel& Mixer::kernel(f32 cutoff) {
    for (const auto& k : kernels_) {
        if (std::fabs(k->cutoff - cutoff) < 1e-4f) return *k;
    }
    kernels_.push_back(std::make_unique<Kernel>(cutoff));
    return *kernels_.back();
}

// Downsampling (a source played faster than the output rate) needs a lower cutoff against
// aliasing; cutoffs are rounded to 1/64 so pitch changes reuse a few kernels.
const Mixer::Kernel& Mixer::kernelForStep(f64 step) {
    if (step <= 1) return kernel(1.0f);
    return kernel(std::max(1.0f / 64, std::floor(f32(64.0 / step)) / 64));
}

Mixer::VoiceId Mixer::play(std::shared_ptr<Source> source, f32 gainLeft, f32 gainRight, f32 delay) {
    if (!source || source->channels() == 0 || source->sampleRate() == 0) return 0;
    auto v = std::make_unique<Voice>();
    v->channels = source->channels();
    v->rate = source->sampleRate();
    v->step = f64(v->rate) / outputRate_;
    v->buf.assign(size_t(kBufferFrames) * v->channels, 0.0f);
    v->bufFrames = kHalfTaps - 1;  // silence before the first frame
    v->pos = kHalfTaps - 1;
    v->source = std::move(source);
    v->gain.assign(size_t(v->channels) * 2, 0);
    v->target.assign(size_t(v->channels) * 2, 0);
    v->scratchGain.assign(size_t(v->channels) * 2, 0);
    v->scratchDelta.assign(size_t(v->channels) * 2, 0);
    v->scratchSource.assign(v->channels, 0);
    v->low.assign(v->channels, 0);
    v->band.assign(v->channels, 0);
    v->highLow.assign(v->channels, 0);
    v->highBand.assign(v->channels, 0);
    if (v->channels == 1) {
        v->gain[0] = v->target[0] = gainLeft;
        v->gain[1] = v->target[1] = gainRight;
    } else {
        for (u32 c = 0; c < v->channels; c++)
            v->gain[size_t(c) * 2 + (c & 1)] = v->target[size_t(c) * 2 + (c & 1)] =
                (c & 1) ? gainRight : gainLeft;
    }
    v->delayFrames = std::max(0.0, f64(delay) * outputRate_);
    std::lock_guard<std::mutex> lock(mutex_);
    v->kernel = &kernelForStep(v->step);
    v->id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;
    const VoiceId id = v->id;
    voices_.push_back(std::move(v));
    return id;
}

void Mixer::setGain(VoiceId id, f32 left, f32 right) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& v : voices_) {
        if (v->id == id && !v->stopping) {
            std::fill(v->target.begin(), v->target.end(), 0.0f);
            if (v->channels == 1) {
                v->target[0] = left;
                v->target[1] = right;
            } else {
                for (u32 c = 0; c < v->channels; c++)
                    v->target[size_t(c) * 2 + (c & 1)] = (c & 1) ? right : left;
            }
        }
    }
}

void Mixer::setMatrix(VoiceId id, std::span<const f32> gains) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& v : voices_) {
        if (v->id == id && !v->stopping && gains.size() == v->target.size()) {
            std::copy(gains.begin(), gains.end(), v->target.begin());
            break;
        }
    }
}

void Mixer::setPitch(VoiceId id, f32 pitch) {
    pitch = std::clamp(pitch, 0.001f, 20.0f);
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& v : voices_) {
        if (v->id != id || v->pitch == pitch) continue;
        v->pitch = pitch;
        // The voice's frequency in whole Hz, like SLib's (+0x12C).
        const f64 hz = std::floor(f64(v->rate) * pitch + 0.5);
        v->step = std::max(1.0, hz) / outputRate_;
        v->kernel = &kernelForStep(v->step);
    }
}

void Mixer::setFilter(VoiceId id, f32 lowHz, f32 highHz, f32 oneOverQ) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& v : voices_) {
        if (v->id != id) continue;
        v->lowpassHz = std::clamp(lowHz, 0.0f, 20000.0f);
        v->highpassHz = std::clamp(highHz, 0.0f, 20000.0f);
        v->oneOverQ = std::clamp(oneOverQ, 0.7f, 10.0f);
        break;
    }
}

void Mixer::setReverbSend(VoiceId id, f32 gain) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& v : voices_) {
        if (v->id == id) {
            v->reverbSend = std::max(0.0f, gain);
            break;
        }
    }
}

void Mixer::setReverb(const ReverbSettings& settings) {
    std::lock_guard<std::mutex> lock(mutex_);
    reverb_.set(settings);
}

void Mixer::setEchoSend(VoiceId id, f32 gain) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& v : voices_) {
        if (v->id == id) {
            v->echoSend = std::max(0.0f, gain);
            break;
        }
    }
}

void Mixer::setEcho(const EchoSettings& settings) {
    std::lock_guard<std::mutex> lock(mutex_);
    echo_.set(settings);
}

void Mixer::stop(VoiceId id) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& v : voices_) {
        if (v->id == id) v->stopping = true;
    }
}

void Mixer::setPaused(VoiceId id, bool paused) {
    std::lock_guard<std::mutex> lock(mutex_);
    for (auto& v : voices_)
        if (v->id == id) v->paused = paused;
}

bool Mixer::playing(VoiceId id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& v : voices_) {
        if (v->id == id) return !v->done;
    }
    return false;
}

f64 Mixer::playedFrames(VoiceId id) const {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& v : voices_)
        if (v->id == id) return std::max(0.0, v->played + v->pos - f64(kHalfTaps - 1));
    return 0;
}

size_t Mixer::voiceCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return voices_.size();
}

void Mixer::render(f32* out, u32 frames) {
    std::fill_n(out, size_t(frames) * 2, 0.0f);
    std::lock_guard<std::mutex> lock(mutex_);
    reverbSends_.assign(size_t(frames) * 2, 0.0f);
    echoSends_.assign(size_t(frames) * 2, 0.0f);
    const f32 stopStep = 1.0f / (kStopSeconds * outputRate_);
    for (auto& vp : voices_) {
        Voice& v = *vp;
        if (v.done) continue;
        if (v.stopping && (!v.started || v.paused)) {
            v.done = true;
            continue;
        }
        if (v.paused) continue;
        if (!v.source->ready()) continue;
        u32 first = 0;
        if (!v.started) {
            if (v.delayFrames >= frames) {
                v.delayFrames -= frames;
                continue;
            }
            first = u32(v.delayFrames);
            v.delayFrames = 0;
            v.started = true;
        }
        const u32 n = frames - first;
        // Linear gain ramp across the block, or a quick fade out when stopping.
        const u32 ch = v.channels;
        auto& g = v.scratchGain;
        auto& dg = v.scratchDelta;
        std::copy(v.gain.begin(), v.gain.end(), g.begin());
        for (size_t s = 0; s < g.size(); s++) dg[s] = n ? (v.target[s] - v.gain[s]) / f32(n) : 0.0f;
        auto& source = v.scratchSource;
        // XAUDIO2_FILTER_PARAMETERS uses 2 sin(pi * cutoff / sampleRate), clamped to 1.
        // At 1 the low-pass filter is bypassed (XAudio2's documented setting).
        const f32 filterF = std::min(1.0f, 2.0f * std::sin(f32(M_PI) * v.lowpassHz / outputRate_));
        const f32 highF = std::min(1.0f, 2.0f * std::sin(f32(M_PI) * v.highpassHz / outputRate_));
        f32* o = out + size_t(first) * 2;
        for (u32 f = 0; f < n; f++, o += 2) {
            if (v.pos >= v.end) {
                v.done = true;
                break;
            }
            if (!v.fill()) break;  // starved stream: silence for the rest of the block
            if (v.pos >= v.end) {
                v.done = true;
                break;
            }
            const i64 i = i64(v.pos);
            const f64 frac = (v.pos - f64(i)) * kPhases;
            const int p = std::min(int(frac), kPhases - 1);
            const f32 t = f32(frac - p);
            const f32* r0 = &v.kernel->rows[size_t(p) * kTaps];
            const f32* r1 = r0 + kTaps;
            const f32* in = v.buf.data() + size_t(i - (kHalfTaps - 1)) * ch;
            std::fill(source.begin(), source.end(), 0.0f);
            for (int k = 0; k < kTaps; k++) {
                const f32 h = r0[k] + (r1[k] - r0[k]) * t;
                const f32* frame = in + size_t(k) * ch;
                for (u32 c = 0; c < ch; c++) source[c] += frame[c] * h;
            }
            if (filterF < 1.0f) {
                for (u32 c = 0; c < ch; c++) {
                    // Solve XAudio2's state-variable filter equations for this sample. The
                    // low/band states are kept per source channel across render blocks.
                    const f32 high = (source[c] - v.low[c] - (filterF + v.oneOverQ) * v.band[c]) /
                                     (1.0f + filterF * filterF);
                    v.band[c] += filterF * high;
                    v.low[c] += filterF * v.band[c];
                    source[c] = v.low[c];
                }
            } else {
                std::copy(source.begin(), source.end(), v.low.begin());
                std::fill(v.band.begin(), v.band.end(), 0.0f);
            }
            if (v.highpassHz > 0) {
                for (u32 c = 0; c < ch; c++) {
                    const f32 high = (source[c] - v.highLow[c] - (highF + v.oneOverQ) * v.highBand[c]) /
                                     (1.0f + highF * highF);
                    v.highBand[c] += highF * high;
                    v.highLow[c] += highF * v.highBand[c];
                    source[c] = high;
                }
            } else {
                std::copy(source.begin(), source.end(), v.highLow.begin());
                std::fill(v.highBand.begin(), v.highBand.end(), 0.0f);
            }
            if (v.stopping) {
                for (size_t s = 0; s < g.size(); s++)
                    g[s] = std::max(0.0f, g[s] - stopStep * std::max(v.gain[s], 1e-3f));
            } else {
                for (size_t s = 0; s < g.size(); s++) g[s] += dg[s];
            }
            f32 reverb[2]{};
            for (u32 c = 0; c < ch; c++) {
                o[0] += source[c] * g[size_t(c) * 2];
                o[1] += source[c] * g[size_t(c) * 2 + 1];
                if (ch == 1) reverb[0] = reverb[1] = source[c];
                else reverb[c & 1] += source[c];
            }
            if (v.reverbSend > 0) {
                const size_t dst = size_t(first + f) * 2;
                reverbSends_[dst] += reverb[0] * v.reverbSend;
                reverbSends_[dst + 1] += reverb[1] * v.reverbSend;
            }
            if (v.echoSend > 0) {
                const size_t dst = size_t(first + f) * 2;
                echoSends_[dst] += reverb[0] * v.echoSend;
                echoSends_[dst + 1] += reverb[1] * v.echoSend;
            }
            v.pos += v.step;
            if (v.stopping && std::all_of(g.begin(), g.end(), [](f32 value) { return value <= 0; })) {
                v.done = true;
                break;
            }
        }
        if (v.stopping) std::copy(g.begin(), g.end(), v.gain.begin());
        else v.gain = v.target;
        if (v.stopping && std::all_of(v.gain.begin(), v.gain.end(), [](f32 value) { return value <= 0; }))
            v.done = true;
    }
    // Finished voices are dropped here; the game thread sees them as not playing.
    voices_.erase(std::remove_if(voices_.begin(), voices_.end(), [](const auto& v) { return v->done; }),
                  voices_.end());
    reverb_.process(out, reverbSends_.data(), frames);
    echo_.process(out, echoSends_.data(), frames);
    const f32 master = masterGain_.load(std::memory_order_relaxed);
    if (master != 1.0f)
        for (size_t i = 0; i < size_t(frames) * 2; ++i) out[i] *= master;
}

}  // namespace snd
