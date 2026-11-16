#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include "Gear/Core/Types.h"

namespace LyN::Bink {

// Decoded planes from one Bink frame. The PC player registers four Bink frame buffers
// (0x6AED50 -> BinkGetFrameBuffersInfo/BinkRegisterFrameBuffers); this keeps the planes
// separate until the render path consumes them.
struct Frame {
    u32 width = 0;
    u32 height = 0;
    double time = 0;
    std::vector<u8> y, u, v, a;
};

struct AudioChunk {
    u32 sampleRate = 0;
    u32 channels = 0;
    std::vector<i16> samples;  // interleaved
};

// The codec behind the exe's BinkOpen/DoFrame/NextFrame/Wait/Close call layer
// (0x6AED50, 0x6AF890, 0x6AFA10, 0x6AE040). Input is read from the user's BFZ data at
// run time; neither encoded nor decoded game content is written to disk.
class Stream {
public:
    explicit Stream(std::vector<u8> encoded);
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

}  // namespace LyN::Bink
