#include "eve/tracks/sound.h"

#include <algorithm>
#include <cstdlib>

#include "core/log.h"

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
    // The instance follows the track's object (slib::ai vt+0x90 with the track's +8, 0xC32AF0: its
    // localizer takes the object's position), the event's own object when the track binds none
    // (0x6FE970): an in-world video's sound plays at its monitor. None resolved: not positioned.
    obj::GameObject* target = event.targetObject(track);
    if ((event.transport().state(track).flags & 4) == 0 && c.resourceKey) {
        if (instance_) sound->stop(instance_);
        snd::PlayParams params;
        if (target) {
            params.positioned = true;
            params.position = target->zd_PosGet();
        }
        instance_ = sound->play(c.resourceKey, c.slibType, params);
        // (Tools: with ZD_SND_LOG, as the level's emitters', snd/world.cpp)
        if (instance_ && std::getenv("ZD_SND_LOG"))
            LOG_INFO("sound: event %08X track %zu plays %s", event.owner()->key(), track, sound->describe(instance_).c_str());
    }
    if (instance_ && target) sound->setPosition(instance_, target->zd_PosGet());
}

void SoundTrack::stop(EventModifier& event) {
    if (!event.owner()) return;
    if (snd::System* sound = event.owner()->world().eventSound(); sound && instance_) sound->stop(instance_);
    instance_ = 0;
}

}  // namespace eve
