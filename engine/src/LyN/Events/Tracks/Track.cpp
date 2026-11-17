#include "Events/Tracks/Track.h"

#include <algorithm>
#include <span>
#include <cstring>
#include <cstdlib>
#include <optional>

#include "Events/TrackList.h"
#include "Events/Tracks/TracksAnimation.h"
#include "Events/Tracks/CameraOrder.h"
#include "Events/Tracks/CinematicTrack.h"
#include "Events/Tracks/Snapshot.h"
#include "Events/Tracks/Transform.h"
#include "Actions/ActionModifier.h"
#include "Actions/Tree/NodeAction.h"
#include "Gear/Logging/Log.h"
#include "Events/EventModifier.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Bytes.h"
#include "Objects/GameObject.h"
#include "Script/Environment.h"
#include "Script/Evaluator.h"
#include "World/Objects.h"
#include "AiNative/ClassRegistrator.h"
#include "Bink/BinkPlayer.h"
#include "Sound/SLib/System/SLibSystem.h"

// Track (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Track.cpp                          (no class of its own)
//   action.cpp                         (no class of its own)
//   parameter.cpp                      (no class of its own)
//   script.cpp                         (no class of its own)
//   trigger.cpp                        (no class of its own)
//   video.cpp                          (no class of its own)
//   sound.cpp                          (no class of its own)

namespace LyN::Events {

std::unique_ptr<EventTrack> makeEventTrack(const EventTrackRef& ref) {
    switch (ref.type) {
        case 1:
            return std::make_unique<ScriptTrack>();
        case 2:
        case 3:
        case 14:
            return std::make_unique<TransformTrack>();
        case 7:
        case 8:
        case 9:
            return std::make_unique<ParameterTrack>();
        case 10:
            return std::make_unique<SoundTrack>();
        case 12:
            return std::make_unique<CameraOrderTrack>();
        case 13:
            return std::make_unique<ActionTrack>();
        case 17:
            return std::make_unique<AnimationTrack>();
        case 20:
            return std::make_unique<SnapshotTrack>();
        case 21:
        case 22:
            return std::make_unique<TriggerTrack>();
        case 23:
            return std::make_unique<CinaTrack>();
        case 24:
            return std::make_unique<VideoTrack>();
        default:
            return std::make_unique<EventTrack>();  // 11: a comment (0x61DAC0, empty)
    }
}

void ActionTrack::apply(EventModifier& event, size_t track, size_t cue, f32) {
    // 0x83CB70: use the resolved track modifier, not another ACT on the
    // object. Repeated frames of the same cue must not restart the action.
    auto* kit = dynamic_cast<LyN::Actions::Modifier*>(event.linkedModifier(track));
    if (!kit || !kit->kit() || !kit->skeletonModifier()) return;
    auto* node = dynamic_cast<LyN::Actions::NodeAction*>(kit->currentNode);
    if (!node) return;
    const EventComponent& file = event.component();
    const EventCueRef& key = file.timeline.tracks[track].cues[cue];

    // 0x83C970, version 4: marker, version, action, old flags,
    // play speed, start frame. The consumer does not read play speed.
    if (key.payloadSize != 17) return;
    const auto data = file.trackList.data().subspan(key.payload, key.payloadSize);
    const u16 action = Gear::readU16(data.data() + 5);
    if (node->number == action) return;
    node->actionSet(action, 0);  // 0x77BE50, including authored transitions
    const u16 startFrame = Gear::readU16(data.data() + 15);
    if (startFrame != 0) {
        const f32 duration = node->totalPlayTime(); // vt+0x20
        if (duration != -1.0f) node->setRatio((f32(startFrame) / 60.0f) / duration);
    }

    if (Gear::traceOn(Gear::Channel::Eve))
        Gear::trace(Gear::Channel::Eve, "EVE %08X action track %zu cue %zu: action %u start %u\n", event.fileKey(),
                    track, cue, action, startFrame);
}

namespace {
// 0x6FE890: the cubic Bézier from p0 to p3 through p1 and p2
f32 bezier(f32 p0, f32 p1, f32 p2, f32 p3, f32 t) {
    const f32 u = 1.0f - t;
    return p3 * t * t * t + p2 * 3.0f * t * t * u + p1 * 3.0f * t * u * u + u * p0 * u * u;
}
}  // namespace

void ParameterTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    // 0x83C3F0
    const EventComponent& file = event.component();
    const EventTrackRef& ref = file.timeline.tracks[track];
    if (ref.type != 7 || cue + 1 >= ref.cues.size()) return;

    // 0x6FE970: the bound object's modifier of the class and rank the track names (+0xC); none: nothing
    LyN::Objects::Modifier* modifier = event.linkedModifier(track);
    if (!modifier) return;

    // The cue and the one after it: cue 0 after the last before the terminal marker
    const EventCueRef& now = ref.cues[cue];
    const EventCueRef& next = ref.cues[cue + 2 == ref.cues.size() ? 0 : cue + 1];
    const auto data = file.trackList.data();

    // A cue's value (+0x24) and its control points (+0xC, +0x18): the payload's three vectors' x
    auto value = [&](const EventCueRef& c, size_t at) {
        return c.payloadSize >= at + 4 ? Gear::readF32(data.data() + c.payload + at) : 0.0f;
    };

    f32 v = 0;
    if (now.flags & 0x10)
        v = value(now, 0);  // held
    else if (now.flags & 0x20)
        v = bezier(value(now, 0), value(now, 12), value(now, 24), value(next, 0), fraction);
    else
        v = (value(next, 0) - value(now, 0)) * fraction + value(now, 0);
    modifier->setf(ref.param1, v);  // vt+0x80(param, index 0, value)
}

void ScriptTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    // 0x839450 dispatches the cue's compiled SCR words with the linked
    // target from 0x6FE970 as its current object, with no "me" modifier: the
    // same evaluator and natives as an .efc's.
    const EventComponent& file = event.component();
    const auto it = std::find_if(file.scripts.begin(), file.scripts.end(),
                                 [track](const EventScriptTrack& t) { return t.trackIndex == track; });
    LyN::Objects::GameObject* target = event.targetObject(track);

    if (Gear::traceOn(Gear::Channel::Eve) && fraction < 0.02f) {  // (a cue's first frames)
        const EventTrackRef& ref = file.timeline.tracks[track];
        const LyN::Objects::Modifier* linked = event.linkedModifier(track);
        Gear::trace(Gear::Channel::Eve,
                    "EVE %08X script track %zu cue %zu: object %u flags %X modifier %08X: %s %08X\n", event.fileKey(),
                    track, cue, ref.objectIndex, ref.flags, ref.modifier, linked ? "linked" : "none",
                    linked ? linked->fileKey() : 0);
    }

    if (it == file.scripts.end() || cue >= it->cues.size() || !target || it->cues[cue].words.empty()) return;
    LyN::World::Objects& world = event.owner()->world();
    LyN::Script::Environment env(world);
    const LyN::Script::Variables empty{};
    LyN::Script::Evaluator eval(empty, nullptr, nullptr, &env, world.scrObjectWord(target));
    const auto& words = it->cues[cue].words;

    // EVE's script runner (0x839450) seeds the current OBJ from the
    // track binding. When the compiled expression starts with a literal
    // zero followed by select-OBJ, it skips that three-word header before
    // dispatching the remaining operations; evaluating the header would
    // select a null OBJ instead of the bound one.
    const bool boundObjectHeader =
        words.size() >= 3 && words[0] == 0x00190000 && words[1] == 0 && words[2] == 0x080C0000;

    // After it, more than six words starting with a null modifier literal (0x001A0000, 0) and
    // ultramdf (0x080D0000): that header skipped too, and ultramdf's selection (+0x24010) the
    // track's linked modifier (the state's +0xC, 0x6FE970), for the first native that consumes one.
    // The shelters' sleeps switch their fade so (CineEVT_RTC_BuckFG_Sleep track 16: flags 0x160,
    // the loaded worlds' class-40 block of ID 0x155, BuckFG_ShelterSleep_RTC_CINE.rdp,
    // MDF_ControlApplySet 1 at its frame 420 and 0 at 597)
    const bool linkedModifierHeader =
        boundObjectHeader && words.size() > 6 && words[3] == 0x001A0000 && words[4] == 0 && words[5] == 0x080D0000;
    const size_t header = linkedModifierHeader ? 6 : boundObjectHeader ? 3 : 0;

    if (linkedModifierHeader) eval.selectModifier(env.handle(event.linkedModifier(track)));
    const std::span<const u32> body(words.data() + header, words.size() - header);

    // 0x839450 runs the words until any status; status 3 (the bound object destroyed
    // itself, 0x6CDDC0) ends the cue's script as a return does.
    const LyN::Script::EvalResult result = eval.run(body);
    if (result.status != LyN::Script::EvalResult::kReturned && result.status != LyN::Script::EvalResult::kAborted)
        Gear::logCoded("EVE", Gear::Severity::Warning, 9002, "$k%08X track %zu cue %zu: SCR %08X %s", event.fileKey(),
                       track, cue, result.opcode, result.reason.c_str());
}

void TriggerTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;

    // Type 22's 0x83B340 calls 0x700CD0 with the cue's reflected
    // ai::Trigger stock. Type 21's 0x841960 uses the optional trigger
    // in its metadata, after 0x463890 delivers the OLI dialogue cue.
    // Both stocks use 0x7AC550's KUHC framing. The DLL registered the
    // same ai::Trigger executor with the class registry at library start.
    // [I, T113] The engine/gamecode crossing is a registered callback with a fresh trigger per
    // cue, and the dialogue stock is rebuilt with only its line key and duration.
    const EventComponent& file = event.component();
    const EventTrackRef& ref = file.timeline.tracks[track];
    const auto data = file.trackList.data();
    size_t pos = 0, size = 0;

    if (ref.type == 22 && cue < ref.cues.size()) {
        pos = ref.cues[cue].payload + 4;  // 0x83B2C0: version, then CHUK
        size = ref.cues[cue].payloadSize - 4;
    } else if (ref.type == 21 && ref.metadataSize > 8) {
        pos = ref.metadata + 8;  // 0x8415D0: version, flags, CHUK
        size = ref.metadataSize - 8;
    }

    if (size >= 16 && pos <= data.size() && size <= data.size() - pos &&
        std::memcmp(data.data() + pos, "KUHC", 4) == 0) {
        const LyN::AiNative::ClassRegistrator& classes = event.owner()->world().classes();
        i32 result = -2;
        if (ref.type == 22) {
            result = classes.eventTriggerRun(data.data() + pos, size, event.owner());
        } else if (cue < ref.cues.size() && ref.cues[cue].payloadSize >= 8) {
            const size_t cuePos = ref.cues[cue].payload;
            const u32 stored = Gear::readU32(data.data() + cuePos);
            const u32 lineKey = file.trackList.keyAt(cuePos, stored);

            // 0x841960: metadata flags +0x3C bit 2 replaces the cue's
            // duration with 10000 seconds (0x461C4000). The doctor's
            // dialogue uses this to let a voice finish beyond its cue.
            const u32 flags = Gear::readU32(data.data() + ref.metadata + 4);
            const f32 duration = flags & 2 ? 10000.0f : event.transport().state(track).cueDuration;
            result = classes.eventDialogueRun(data.data() + pos, size, event.owner(), lineKey, duration);
            if (Gear::traceOn(Gear::Channel::Eve))
                Gear::trace(Gear::Channel::Eve, "EVE %08X dialogue track %zu line %08X duration %.3f\n",
                            event.fileKey(), track, lineKey, duration);
        }

        if (Gear::traceOn(Gear::Channel::Eve))
            Gear::trace(Gear::Channel::Eve, "EVE %08X track %zu cue %zu: %s -> %d\n", event.fileKey(), track, cue,
                        ref.type == 22 ? "trigger" : "dialogue", result);
    }
}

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
