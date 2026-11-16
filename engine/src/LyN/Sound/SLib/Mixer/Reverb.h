#pragma once

#include <array>
#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::Sound {

// The room preset comes from an .smx aux effect (0x5EA460 -> 0x5EBE20 -> 0x5F9490).
// The original processes it with XAPOFX. This stereo delay network consumes its actual
// timing, gain, decay, filter, density and room-size parameters, but is not XAPOFX bit-exact.
struct ReverbSettings {
    bool enabled = false;
    f32 wetGain = 0;
    u32 reflectionsDelayMs = 0;
    u8 reverbDelayMs = 0;
    f32 roomFilterHz = 5000;
    f32 roomMainDb = 0;
    f32 roomHFDb = 0;
    f32 reflectionsDb = 0;
    f32 reverbDb = 0;
    f32 decaySec = 1;
    f32 density = 100;
    f32 roomSize = 70;
};

class Reverb {
public:
    explicit Reverb(u32 sampleRate);
    void set(const ReverbSettings& settings) { settings_ = settings; }
    void process(f32* output, const f32* sends, u32 frames);

private:
    struct Comb {
        std::vector<f32> delay;
        size_t cursor = 0;
        f32 damped = 0;
    };

    u32 sampleRate_;
    ReverbSettings settings_;
    std::vector<f32> predelay_;
    size_t preCursor_ = 0;
    std::array<Comb, 4> combs_;
};

}  // namespace LyN::Sound
