#include "Sound/SLib/Mixer/Reverb.h"

#include <algorithm>
#include <cmath>

namespace LyN::Sound {

namespace {
f32 dbToGain(f32 db) { return std::pow(10.0f, db * 0.05f); }

// The index `count` samples behind the cursor in a ring of `size` (the cursor is below size and the count at most
// size - 1, so one subtraction wraps it: the same index as the modulo's, without a division per sample)
size_t behind(size_t cursor, size_t count, size_t size) {
    const size_t at = cursor + size - std::min(count, size - 1);
    return at >= size ? at - size : at;
}

// The next index of a ring
size_t advance(size_t cursor, size_t size) { return cursor + 1 == size ? 0 : cursor + 1; }
}  // namespace

Reverb::Reverb(u32 sampleRate) : sampleRate_(sampleRate), predelay_(size_t(sampleRate) / 2 + 1, 0.0f) {
    for (Comb& c : combs_) c.delay.assign(size_t(sampleRate) / 4 + 1, 0.0f);
}

void Reverb::process(f32* output, const f32* sends, u32 frames) {
    if (!settings_.enabled || settings_.wetGain <= 0) return;
    const f32 size = std::clamp(settings_.roomSize, 1.0f, 100.0f) / 70.0f;
    const f32 density = std::clamp(settings_.density, 0.0f, 100.0f) * 0.01f;
    const f32 decay = std::clamp(settings_.decaySec, 0.1f, 20.0f);
    const f32 main = dbToGain(std::clamp(settings_.roomMainDb, -100.0f, 0.0f));
    const f32 early = settings_.wetGain * main * dbToGain(std::clamp(settings_.reflectionsDb, -100.0f, 20.0f));
    const f32 late = settings_.wetGain * main * dbToGain(std::clamp(settings_.reverbDb, -100.0f, 20.0f));
    const f32 hz = std::clamp(settings_.roomFilterHz, 20.0f, 20000.0f);
    const f32 hfGain = dbToGain(std::clamp(settings_.roomHFDb, -100.0f, 0.0f));
    const f32 damp = std::clamp((1.0f - std::exp(-2.0f * f32(M_PI) * hz / sampleRate_)) * hfGain, 0.01f, 1.0f);
    const size_t reflectionTap = size_t(std::clamp(settings_.reflectionsDelayMs, 0u, 300u) * sampleRate_ / 1000u);
    const size_t lateTap = reflectionTap + size_t(std::min<u32>(settings_.reverbDelayMs, 85u) * sampleRate_ / 1000u);
    constexpr f32 delays[4] = {0.031f, 0.037f, 0.041f, 0.047f};
    size_t taps[4];
    f32 feedback[4];

    for (int c = 0; c < 4; c++) {
        taps[c] = std::clamp<size_t>(size_t(delays[c] * size * sampleRate_), 1, combs_[c].delay.size() - 1);
        feedback[c] = std::pow(0.001f, f32(taps[c]) / (sampleRate_ * decay)) * (0.75f + 0.25f * density);
    }

    for (u32 f = 0; f < frames; f++) {
        const f32 input = 0.5f * (sends[size_t(f) * 2] + sends[size_t(f) * 2 + 1]);
        predelay_[preCursor_] = input;
        const f32 reflected = predelay_[behind(preCursor_, reflectionTap, predelay_.size())];
        const f32 reverbed = predelay_[behind(preCursor_, lateTap, predelay_.size())];
        preCursor_ = advance(preCursor_, predelay_.size());
        f32 sides[2] = {};
        for (int c = 0; c < 4; c++) {
            Comb& comb = combs_[c];
            const f32 tap = comb.delay[behind(comb.cursor, taps[c], comb.delay.size())];
            comb.damped += (tap - comb.damped) * damp;
            comb.delay[comb.cursor] = reverbed + comb.damped * feedback[c];
            comb.cursor = advance(comb.cursor, comb.delay.size());
            sides[c & 1] += tap;
        }

        output[size_t(f) * 2] += early * reflected * 0.7f + late * sides[0] * 0.25f;
        output[size_t(f) * 2 + 1] += early * reflected * 0.7f + late * sides[1] * 0.25f;
    }
}

}  // namespace LyN::Sound
