#include "Sound/SLib/Mixer/Echo.h"

#include <algorithm>

namespace LyN::Sound {

Echo::Echo(u32 sampleRate) : sampleRate_(sampleRate) {
    // FXEcho's longest delay is 2000 ms
    for (std::vector<f32>& l : line_) l.assign(size_t(sampleRate) * 2 + 2, 0.0f);
}

void Echo::process(f32* output, const f32* sends, u32 frames) {
    const size_t size = line_[0].size();

    // The repeat of an input is the input `delay` ago, plus the feedback times the repeat `delay` ago:
    // out[n] = in[n − D] + feedback · out[n − D]. The line holds in[n] + feedback · out[n] (what the
    // delayed read returns), so the wet signal is the line's value D samples back.
    const f32 delayMs = std::clamp(settings_.delayMs, 1.0f, 2000.0f);
    const size_t delay = std::clamp<size_t>(size_t(delayMs * 0.001f * f32(sampleRate_) + 0.5f), 1, size - 1);
    const f32 feedback = std::clamp(settings_.feedback, 0.0f, 1.0f);
    const bool on = settings_.enabled;

    for (u32 f = 0; f < frames; f++) {
        // `delay` behind the cursor (the cursor is below size and the delay at most size - 1: one subtraction wraps)
        const size_t behind = cursor_ + size - delay;
        const size_t readAt = behind >= size ? behind - size : behind;
        for (int c = 0; c < 2; c++) {
            const f32 in = sends[size_t(f) * 2 + size_t(c)];
            f32& slot = line_[c][cursor_];
            const f32 delayed = line_[c][readAt];

            slot = in + feedback * delayed;
            if (on) output[size_t(f) * 2 + size_t(c)] += delayed * settings_.wetGain;
        }

        cursor_ = cursor_ + 1 == size ? 0 : cursor_ + 1;
    }
}

}  // namespace LyN::Sound
