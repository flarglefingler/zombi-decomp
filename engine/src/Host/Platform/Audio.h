#pragma once

#include <functional>
#include <memory>

#include "Gear/Core/Types.h"

// Audio output. The macOS implementation (platform/macos/audio.mm) is a CoreAudio output unit
// with a render callback; everything above this layer is plain C++.
namespace Host::Platform {

class AudioOutput {
public:
    // Called on the audio thread: fill `frames` interleaved stereo float32 frames.
    using Render = std::function<void(f32* out, u32 frames)>;

    // Opens the default output device and starts pulling from `render` at `sampleRate`
    // (the system converts to the device's own rate). nullptr if there's no device.
    static std::unique_ptr<AudioOutput> open(u32 sampleRate, Render render);
    virtual ~AudioOutput() = default;
};

}  // namespace Host::Platform
