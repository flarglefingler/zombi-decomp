#include "Events/Tracks/sound.h"

#include <algorithm>
#include <cstdlib>
#include <optional>

#include "Gear/Logging/Log.h"

#include "Events/EventModifier.h"
#include "Objects/GameObject.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Events {

void SoundTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;

    // 0x839CD0: the cue's type and resource are passed to SLib. The old
    // instance is stopped when the resource changes, and vt+0x54 (0x83A030)
    // stops it when the track ends.
    const EventComponent& file = event.component();
    const auto it = std::find_if(file.sounds.begin(), file.sounds.end(),
                                 [track](const EventSoundTrack& t) { return t.trackIndex == track; });

    if (it == file.sounds.end() || cue >= it->cues.size()) return;
    LyN::Sound::System* sound = event.owner()->world().eventSound();
    if (!sound) return;
    const EventSoundCue& c = it->cues[cue];
    const size_t mark = cue + 1;

    // A cue without a resource stops what plays and takes the slot
    if (!c.resourceKey) {
        if (instance_) sound->stop(instance_);  // vt+0x68
        instance_ = 0;
        slotCue_ = mark;
        return;
    }

    // The instance follows the track's object (slib::ai vt+0x90 with the track's +8, 0xC32AF0: its
    // localizer takes the object's position), the event's own object when the track binds none
    // (0x6FE970): an in-world video's sound plays at its monitor. None resolved: not positioned.
    LyN::Objects::GameObject* target = event.targetObject(track);

    // The slot holds another cue's sound: it stops
    if (instance_ && slotCue_ != mark) {
        sound->stop(instance_);
        instance_ = 0;
    }

    // None for this cue yet: it starts
    if (!instance_ && slotCue_ != mark) {
        LyN::Sound::PlayParams params;
        if (target) {
            params.positioned = true;
            params.position = target->posGet();
        }

        instance_ = sound->play(c.resourceKey, c.slibType, params);
        slotCue_ = mark;

        // (Tools: with ZD_SND_LOG, as the level's emitters', Sound/SoundWorld.cpp)
        if (instance_ && Gear::traceOn(Gear::Channel::Sound))
            Gear::trace(Gear::Channel::Sound, "sound: event %08X track %zu plays %s\n", event.owner()->key(), track,
                        sound->describe(instance_).c_str());
    }

    // A sound that has ended is let go (its state is 1: gone) while time is passing
    const bool timePasses = event.frameDt() != 0.0f;  // DAT_00D93A64
    if (instance_ && slotCue_ == mark && timePasses && !sound->playing(instance_)) instance_ = 0;

    // The sound clock: the cue time is where the sound is (0x839CD0's end: vt+0x78, then vt+0x7C into the state's +0)
    if (instance_ && timePasses)
        if (const std::optional<f32> position = sound->playPosition(instance_))
            event.transport().stateMutable(track).cueTime = *position;
    if (instance_ && target) sound->setPosition(instance_, target->posGet());
}

void SoundTrack::stop(EventModifier& event) {
    if (!event.owner()) return;
    if (LyN::Sound::System* sound = event.owner()->world().eventSound(); sound && instance_) sound->stop(instance_);
    instance_ = 0;
    slotCue_ = 0;
}

}  // namespace LyN::Events
