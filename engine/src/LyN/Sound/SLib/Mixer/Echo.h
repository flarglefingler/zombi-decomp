#pragma once

#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::Sound {

// The echo effect of an aux slot (SLib's effect type 0, class 0x5EC5B0; XAPOFX's FXEcho in the original).
// Its parameters are the preset's: the aux voice's level (mB), the delay in seconds (×1000, clamped to
// 1..2000 ms by 0x5D73B0) and the feedback (clamped to 0..1), with the wet/dry mix fixed at 1 (0x5D73B0
// writes 1.0), since the sound itself reaches the output on its own. The delay line is a functional model
// of FXEcho: each repeat is the last one times the feedback, delayed; XAPOFX's own arithmetic is not
// public (docs/deviations.md 11).
struct EchoSettings {
    bool enabled = false;
    f32 wetGain = 0;   // the aux voice's volume (linear)
    f32 delayMs = 100;
    f32 feedback = 0.5f;
};

class Echo {
public:
    explicit Echo(u32 sampleRate);
    void set(const EchoSettings& settings) { settings_ = settings; }

    // Adds the echo of the interleaved stereo `sends` to `output`
    void process(f32* output, const f32* sends, u32 frames);

private:
    u32 sampleRate_;
    EchoSettings settings_;
    std::vector<f32> line_[2];  // per channel: what has been output (the repeats), a ring
    size_t cursor_ = 0;
};

}  // namespace LyN::Sound
