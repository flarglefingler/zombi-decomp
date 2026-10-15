#pragma once

#include <memory>
#include <unordered_map>

#include "eve/tracks/track.h"

namespace anim { class TrackList; struct Signal; }

// Type 17, an animation (vt+0x38 0x841F30): the cue's track list played on the bound object's
// skeleton from its start frame at its rate, blended from the previous cue's over its blend frames
// (0x841C70), with the sounds its type-1 signals play (0x84BDA0).
namespace eve {

class AnimationTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
    void stop(EventModifier& event) override;

private:
    void stopSounds(EventModifier& event);

    u32 key_ = 0;
    std::shared_ptr<const anim::TrackList> list_;
    u32 previousKey_ = 0;
    std::shared_ptr<const anim::TrackList> previousList_;
    f32 time_ = 0;
    std::unordered_map<const anim::Signal*, u32> sounds_;
};

}  // namespace eve
