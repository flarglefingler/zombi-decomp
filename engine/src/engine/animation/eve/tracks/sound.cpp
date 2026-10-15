#include "eve/tracks/sound.h"

#include <algorithm>

#include "eve/event_modifier.h"
#include "obj/game_object.h"
#include "snd/slib/system.h"
#include "wor/objects.h"

namespace eve {

void SoundTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;
    // 0x839CD0: the cue's type and resource are passed to SLib. The old
    // instance is stopped when the resource changes, and vt+0x54 (0x83A030)
    // stops it when the track ends.
    const EventComponent& file = event.component();
    const auto it = std::find_if(file.sounds.begin(), file.sounds.end(),
        [track](const EventSoundTrack& t) { return t.trackIndex == track; });
    if (it == file.sounds.end() || cue >= it->cues.size()) return;
    snd::System* sound = event.owner()->world().eventSound();
    if (!sound) return;
    const EventSoundCue& c = it->cues[cue];
    if ((event.transport().state(track).flags & 4) == 0 && c.resourceKey) {
        if (instance_) sound->stop(instance_);
        snd::PlayParams params;
        if (obj::GameObject* target = event.targetObject(track); target && target != event.owner()) {
            params.positioned = true;
            params.position = target->zd_PosGet();
        }
        instance_ = sound->play(c.resourceKey, c.slibType, params);
    }
    if (instance_)
        if (obj::GameObject* target = event.targetObject(track); target && target != event.owner())
            sound->setPosition(instance_, target->zd_PosGet());
}

void SoundTrack::stop(EventModifier& event) {
    if (!event.owner()) return;
    if (snd::System* sound = event.owner()->world().eventSound(); sound && instance_) sound->stop(instance_);
    instance_ = 0;
}

}  // namespace eve
