#pragma once

#include <memory>

#include "Events/Tracks/Track.h"

namespace bink {
class Player;
}

// Type 24 (0x18), a Bink video (0x795880): 0x796900 advances the cue's clip until the cue changes
// and 0x796ED0 closes it when the track stops; its frame goes to the track's texture, or the full
// screen (EventVideoFrame).
namespace eve {

class VideoTrack final : public EventTrack {
public:
    VideoTrack();
    ~VideoTrack() override;
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
    void stop(EventModifier& event) override;
    const bink::Frame* videoFrame() const override;

private:
    std::unique_ptr<bink::Player> player_;
    f32 cueTime_ = 0;
};

}  // namespace eve
