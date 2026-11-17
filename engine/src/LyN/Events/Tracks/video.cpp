#include "Events/Tracks/video.h"

#include <algorithm>

#include "Bink/BinkPlayer.h"
#include "Events/EventModifier.h"
#include "Objects/GameObject.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "World/Objects.h"

namespace LyN::Events {

VideoTrack::VideoTrack() = default;
VideoTrack::~VideoTrack() = default;

void VideoTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;

    // 0x796900 advances the active clip until the cue changes; 0x796ED0
    // closes it on track stop. Full-screen and texture tracks share this.
    const EventComponent& file = event.component();
    const auto it = std::find_if(file.videos.begin(), file.videos.end(),
                                 [track](const EventVideoTrack& t) { return t.trackIndex == track; });

    if (it == file.videos.end() || cue >= it->cues.size()) return;
    const EventVideoCue& c = it->cues[cue];
    if (!c.clipKey) return;
    const f32 cueTime = event.transport().state(track).cueTime;
    if (!player_ || (event.transport().state(track).flags & 4) == 0) {
        LyN::World::Objects& world = event.owner()->world();
        LyN::Sound::System* sound = world.eventSound();
        player_ = std::make_unique<LyN::Bink::Player>(world.library(), c.clipKey, sound ? &sound->mixer() : nullptr);
        cueTime_ = 0;
    }

    player_->update(std::max(0.0f, cueTime - cueTime_));
    cueTime_ = cueTime;
}

void VideoTrack::stop(EventModifier& event) {
    if (!event.owner()) return;
    if (player_) player_->close();
    player_.reset();
    cueTime_ = 0;
}

const LyN::Bink::Frame* VideoTrack::videoFrame() const { return player_ ? player_->frame() : nullptr; }

}  // namespace LyN::Events
