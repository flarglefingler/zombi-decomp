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

// The track factory and the track types that need no data of their own: the apply and stop calls of
// ActionTrack (type 13), ParameterTrack (types 7 to 9), ScriptTrack (type 1), TriggerTrack (types 21
// and 22), VideoTrack (type 24) and SoundTrack (type 10), each a mirror of the exe's routine for its type.
// Was: Track.cpp (the factory), action.cpp (ActionTrack), parameter.cpp (ParameterTrack), script.cpp
// (ScriptTrack), trigger.cpp (TriggerTrack), video.cpp (VideoTrack), sound.cpp (SoundTrack), all folded into
// this file in wave 5 (docs/after-finishing/target-structure.csv); each part keeps its own comments,
// addresses and markers. Specs: docs/formats/video.md (types 24 and 7 to 9), docs/formats/animation.md.

namespace LyN::Events {

namespace {

// The track types the factory 0x791590 tells apart (EventTrackRef::type). Type 11, a comment, has no
// class (0x61DAC0, empty): it takes the base EventTrack.
constexpr u8 kTrackTypeScript = 1;           // SCR words (0x839450)
constexpr u8 kTrackTypePosition = 2;         // a position
constexpr u8 kTrackTypeQuaternion = 3;       // a quaternion
constexpr u8 kTrackTypeParameterFloat = 7;   // a float parameter (0x83C3F0)
constexpr u8 kTrackTypeParameterColour = 8;  // a colour parameter
constexpr u8 kTrackTypeParameterVector = 9;  // a vector parameter
constexpr u8 kTrackTypeSound = 10;           // a sound (0x839CD0)
constexpr u8 kTrackTypeCameraOrder = 12;     // a camera order
constexpr u8 kTrackTypeAction = 13;          // an action (0x83CB70)
constexpr u8 kTrackTypeEulerAngles = 14;     // Euler angles
constexpr u8 kTrackTypeAnimation = 17;       // an animation with its signals (0x841F30)
constexpr u8 kTrackTypeSnapshot = 20;        // a snapshot
constexpr u8 kTrackTypeDialogue = 21;        // a dialogue (0x841960)
constexpr u8 kTrackTypeTrigger = 22;         // a trigger (0x83B340)
constexpr u8 kTrackTypeCina = 23;            // a nested CINA
constexpr u8 kTrackTypeVideo = 24;           // a Bink video (0x18, 0x795880)

// The transport's per-track state flags (Transport.cpp): bit 4 is set once the track's cue has been applied.
constexpr u16 kTrackStateCueApplied = 4;

// ActionTrack: the cue's payload, version 4 (0x83C970): marker, version, action, old flags, play speed,
// start frame. The consumer does not read play speed.
constexpr size_t kActionPayloadSize = 17;       // the payload's size in bytes
constexpr size_t kActionIdOffset = 5;           // the action number (u16)
constexpr size_t kActionStartFrameOffset = 15;  // the start frame (u16)
constexpr f32 kActionFramesPerSecond = 60.0f;   // [I] the start frame's rate: seconds = frames / 60

// ParameterTrack: the cue's flags (0x83C3F0, 0x6FE890) and where its values lie in the payload (the x of the
// payload's three vectors: the value, then the two control points).
constexpr u16 kCueFlagHeld = 0x10;              // the cue's value is held (no interpolation)
constexpr u16 kCueFlagBezier = 0x20;            // interpolate along the cubic Bézier through the control points
constexpr size_t kCueValueOffset = 0;           // the cue's value (+0x24 in the exe's record)
constexpr size_t kCueFirstControlOffset = 12;   // the first control point (+0xC)
constexpr size_t kCueSecondControlOffset = 24;  // the second control point (+0x18)

// ScriptTrack: the words of the two headers the runner skips (0x839450; their opcodes are the evaluator's,
// Script/Evaluator.cpp: a literal, then the select of the current object or modifier).
constexpr u32 kWordLiteralObject = 0x00190000;    // a scalar literal (0x746EA0): the object, then its value
constexpr u32 kWordSelectObject = 0x080C0000;     // 0x6FBD40: select ultraobj
constexpr u32 kWordLiteralModifier = 0x001A0000;  // a four-byte scalar literal: the modifier, then its value
constexpr u32 kWordSelectModifier = 0x080D0000;   // 0x6FBA80 -> 0x66E140: select ultramdf
constexpr size_t kBoundObjectHeaderWords = 3;     // literal object, its value, select object
constexpr size_t kLinkedModifierHeaderWords = 6;  // that header, then literal modifier, its value, select modifier
constexpr f32 kScriptTraceFraction = 0.02f;       // [I] the trace names a cue's first frames: fraction below this

// TriggerTrack: where a stock lies in the track's data and what frames it.
constexpr size_t kTriggerPayloadSkip = 4;           // 0x83B2C0: version, then CHUK
constexpr size_t kDialogueMetadataSkip = 8;         // 0x8415D0: version, flags, CHUK
constexpr size_t kDialogueMetadataFlagsOffset = 4;  // the metadata's flags (after its version)
constexpr u32 kDialogueFlagLongDuration = 2;        // 0x841960: metadata flags +0x3C bit 2
constexpr f32 kDialogueLongDuration = 10000.0f;     // 0x461C4000: the duration that flag gives the cue, in seconds
constexpr size_t kStockTagSize = 4;                 // the length of the "KUHC" framing tag the stock starts with
constexpr size_t kStockMinimumSize = 16;            // [I] a stock shorter than this cannot hold its framing header
constexpr size_t kDialogueCueMinimumSize = 8;       // [I] a dialogue cue holds its line key and more
constexpr i32 kStockNotRun = -2;                    // [I] the traced result of a stock that was not run

// 0x6FE890: the cubic Bézier from p0 to p3 through p1 and p2
f32 bezier(f32 p0, f32 p1, f32 p2, f32 p3, f32 t) {
    const f32 u = 1.0f - t;
    return p3 * t * t * t + p2 * 3.0f * t * t * u + p1 * 3.0f * t * u * u + u * p0 * u * u;
}

}  // namespace

// 0x791590
std::unique_ptr<EventTrack> makeEventTrack(const EventTrackRef& ref) {
    switch (ref.type) {
        case kTrackTypeScript:
            return std::make_unique<ScriptTrack>();
        case kTrackTypePosition:
        case kTrackTypeQuaternion:
        case kTrackTypeEulerAngles:
            return std::make_unique<TransformTrack>();
        case kTrackTypeParameterFloat:
        case kTrackTypeParameterColour:
        case kTrackTypeParameterVector:
            return std::make_unique<ParameterTrack>();
        case kTrackTypeSound:
            return std::make_unique<SoundTrack>();
        case kTrackTypeCameraOrder:
            return std::make_unique<CameraOrderTrack>();
        case kTrackTypeAction:
            return std::make_unique<ActionTrack>();
        case kTrackTypeAnimation:
            return std::make_unique<AnimationTrack>();
        case kTrackTypeSnapshot:
            return std::make_unique<SnapshotTrack>();
        case kTrackTypeDialogue:
        case kTrackTypeTrigger:
            return std::make_unique<TriggerTrack>();
        case kTrackTypeCina:
            return std::make_unique<CinaTrack>();
        case kTrackTypeVideo:
            return std::make_unique<VideoTrack>();
        default:
            return std::make_unique<EventTrack>();  // 11: a comment (0x61DAC0, empty)
    }
}

void ActionTrack::apply(EventModifier& event, size_t track, size_t cue, f32) {
    // 0x83CB70: use the resolved track modifier, not another ACT on the
    // object. Repeated frames of the same cue must not restart the action.
    auto* actionsModifier = dynamic_cast<LyN::Actions::Modifier*>(event.linkedModifier(track));
    if (!actionsModifier || !actionsModifier->kit() || !actionsModifier->skeletonModifier()) return;

    auto* node = dynamic_cast<LyN::Actions::NodeAction*>(actionsModifier->currentNode);
    if (!node) return;

    const EventComponent& file = event.component();
    const EventCueRef& cueRef = file.timeline.tracks[track].cues[cue];

    // 0x83C970, version 4: marker, version, action, old flags,
    // play speed, start frame. The consumer does not read play speed.
    if (cueRef.payloadSize != kActionPayloadSize) return;

    const auto data = file.trackList.data().subspan(cueRef.payload, cueRef.payloadSize);
    const u16 action = Gear::readU16(data.data() + kActionIdOffset);
    if (node->number == action) return;

    node->actionSet(action, 0);  // 0x77BE50, including authored transitions
    const u16 startFrame = Gear::readU16(data.data() + kActionStartFrameOffset);
    if (startFrame != 0) {
        const f32 duration = node->totalPlayTime();  // vt+0x20
        if (duration != -1.0f) node->setRatio((f32(startFrame) / kActionFramesPerSecond) / duration);
    }

    if (Gear::traceOn(Gear::Channel::Eve))
        Gear::trace(Gear::Channel::Eve, "EVE %08X action track %zu cue %zu: action %u start %u\n", event.fileKey(),
                    track, cue, action, startFrame);
}

void ParameterTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    // 0x83C3F0
    const EventComponent& file = event.component();
    const EventTrackRef& trackRef = file.timeline.tracks[track];
    if (trackRef.type != kTrackTypeParameterFloat || cue + 1 >= trackRef.cues.size()) return;

    // 0x6FE970: the bound object's modifier of the class and rank the track names (+0xC); none: nothing
    LyN::Objects::Modifier* modifier = event.linkedModifier(track);
    if (!modifier) return;

    // The cue and the one after it: cue 0 after the last before the terminal marker
    const EventCueRef& now = trackRef.cues[cue];
    const EventCueRef& next = trackRef.cues[cue + 2 == trackRef.cues.size() ? 0 : cue + 1];
    const auto data = file.trackList.data();

    // A cue's value (+0x24) and its control points (+0xC, +0x18): the payload's three vectors' x
    auto value = [&](const EventCueRef& cueRef, size_t at) {
        return cueRef.payloadSize >= at + sizeof(f32) ? Gear::readF32(data.data() + cueRef.payload + at) : 0.0f;
    };

    f32 parameterValue = 0;
    if (now.flags & kCueFlagHeld)
        parameterValue = value(now, kCueValueOffset);  // held
    else if (now.flags & kCueFlagBezier)
        parameterValue = bezier(value(now, kCueValueOffset), value(now, kCueFirstControlOffset),
                                value(now, kCueSecondControlOffset), value(next, kCueValueOffset), fraction);
    else
        parameterValue =
            (value(next, kCueValueOffset) - value(now, kCueValueOffset)) * fraction + value(now, kCueValueOffset);

    modifier->setf(trackRef.param1, parameterValue);  // vt+0x80(param, index 0, value)
}

void ScriptTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    // 0x839450 dispatches the cue's compiled SCR words with the linked
    // target from 0x6FE970 as its current object, with no "me" modifier: the
    // same evaluator and natives as an .efc's.
    const EventComponent& file = event.component();
    const auto scriptTrack =
        std::find_if(file.scripts.begin(), file.scripts.end(),
                     [track](const EventScriptTrack& candidate) { return candidate.trackIndex == track; });
    LyN::Objects::GameObject* target = event.targetObject(track);

    if (Gear::traceOn(Gear::Channel::Eve) && fraction < kScriptTraceFraction) {  // (a cue's first frames)
        const EventTrackRef& trackRef = file.timeline.tracks[track];
        const LyN::Objects::Modifier* linked = event.linkedModifier(track);
        Gear::trace(Gear::Channel::Eve,
                    "EVE %08X script track %zu cue %zu: object %u flags %X modifier %08X: %s %08X\n", event.fileKey(),
                    track, cue, trackRef.objectIndex, trackRef.flags, trackRef.modifier, linked ? "linked" : "none",
                    linked ? linked->fileKey() : 0);
    }

    if (scriptTrack == file.scripts.end() || cue >= scriptTrack->cues.size() || !target ||
        scriptTrack->cues[cue].words.empty())
        return;

    LyN::World::Objects& world = event.owner()->world();
    LyN::Script::Environment environment(world);
    const LyN::Script::Variables empty{};
    LyN::Script::Evaluator evaluator(empty, nullptr, nullptr, &environment, world.scrObjectWord(target));
    const auto& words = scriptTrack->cues[cue].words;

    // EVE's script runner (0x839450) seeds the current OBJ from the
    // track binding. When the compiled expression starts with a literal
    // zero followed by select-OBJ, it skips that three-word header before
    // dispatching the remaining operations; evaluating the header would
    // select a null OBJ instead of the bound one.
    const bool boundObjectHeader = words.size() >= kBoundObjectHeaderWords && words[0] == kWordLiteralObject &&
                                   words[1] == 0 && words[2] == kWordSelectObject;

    // After it, more than six words starting with a null modifier literal (0x001A0000, 0) and
    // ultramdf (0x080D0000): that header skipped too, and ultramdf's selection (+0x24010) the
    // track's linked modifier (the state's +0xC, 0x6FE970), for the first native that consumes one.
    // The shelters' sleeps switch their fade so (CineEVT_RTC_BuckFG_Sleep track 16: flags 0x160,
    // the loaded worlds' class-40 block of ID 0x155, BuckFG_ShelterSleep_RTC_CINE.rdp,
    // MDF_ControlApplySet 1 at its frame 420 and 0 at 597)
    const bool linkedModifierHeader = boundObjectHeader && words.size() > kLinkedModifierHeaderWords &&
                                      words[3] == kWordLiteralModifier && words[4] == 0 &&
                                      words[5] == kWordSelectModifier;

    // The header's length: the words the runner skips
    size_t header = 0;
    if (linkedModifierHeader)
        header = kLinkedModifierHeaderWords;
    else if (boundObjectHeader)
        header = kBoundObjectHeaderWords;

    if (linkedModifierHeader) evaluator.selectModifier(environment.handle(event.linkedModifier(track)));
    const std::span<const u32> body(words.data() + header, words.size() - header);

    // 0x839450 runs the words until any status; status 3 (the bound object destroyed
    // itself, 0x6CDDC0) ends the cue's script as a return does.
    const LyN::Script::EvalResult result = evaluator.run(body);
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
    const EventTrackRef& trackRef = file.timeline.tracks[track];
    const auto data = file.trackList.data();
    size_t stockOffset = 0;
    size_t stockSize = 0;

    if (trackRef.type == kTrackTypeTrigger && cue < trackRef.cues.size()) {
        stockOffset = trackRef.cues[cue].payload + kTriggerPayloadSkip;  // 0x83B2C0: version, then CHUK
        stockSize = trackRef.cues[cue].payloadSize - kTriggerPayloadSkip;
    } else if (trackRef.type == kTrackTypeDialogue && trackRef.metadataSize > kDialogueMetadataSkip) {
        stockOffset = trackRef.metadata + kDialogueMetadataSkip;  // 0x8415D0: version, flags, CHUK
        stockSize = trackRef.metadataSize - kDialogueMetadataSkip;
    }

    if (stockSize >= kStockMinimumSize && stockOffset <= data.size() && stockSize <= data.size() - stockOffset &&
        std::memcmp(data.data() + stockOffset, "KUHC", kStockTagSize) == 0) {
        const LyN::AiNative::ClassRegistrator& classes = event.owner()->world().classes();
        i32 result = kStockNotRun;
        if (trackRef.type == kTrackTypeTrigger) {
            result = classes.eventTriggerRun(data.data() + stockOffset, stockSize, event.owner());
        } else if (cue < trackRef.cues.size() && trackRef.cues[cue].payloadSize >= kDialogueCueMinimumSize) {
            const size_t cuePos = trackRef.cues[cue].payload;
            const u32 stored = Gear::readU32(data.data() + cuePos);
            const u32 lineKey = file.trackList.keyAt(cuePos, stored);

            // 0x841960: metadata flags +0x3C bit 2 replaces the cue's
            // duration with 10000 seconds (0x461C4000). The doctor's
            // dialogue uses this to let a voice finish beyond its cue.
            const u32 flags = Gear::readU32(data.data() + trackRef.metadata + kDialogueMetadataFlagsOffset);
            const f32 duration =
                flags & kDialogueFlagLongDuration ? kDialogueLongDuration : event.transport().state(track).cueDuration;

            result = classes.eventDialogueRun(data.data() + stockOffset, stockSize, event.owner(), lineKey, duration);
            if (Gear::traceOn(Gear::Channel::Eve))
                Gear::trace(Gear::Channel::Eve, "EVE %08X dialogue track %zu line %08X duration %.3f\n",
                            event.fileKey(), track, lineKey, duration);
        }

        if (Gear::traceOn(Gear::Channel::Eve))
            Gear::trace(Gear::Channel::Eve, "EVE %08X track %zu cue %zu: %s -> %d\n", event.fileKey(), track, cue,
                        trackRef.type == kTrackTypeTrigger ? "trigger" : "dialogue", result);
    }
}

VideoTrack::VideoTrack() = default;
VideoTrack::~VideoTrack() = default;

void VideoTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;

    // 0x796900 advances the active clip until the cue changes; 0x796ED0
    // closes it on track stop. Full-screen and texture tracks share this.
    const EventComponent& file = event.component();
    const auto videoTrack =
        std::find_if(file.videos.begin(), file.videos.end(),
                     [track](const EventVideoTrack& candidate) { return candidate.trackIndex == track; });

    if (videoTrack == file.videos.end() || cue >= videoTrack->cues.size()) return;

    const EventVideoCue& videoCue = videoTrack->cues[cue];
    if (!videoCue.clipKey) return;

    const f32 cueTime = event.transport().state(track).cueTime;
    if (!player_ || (event.transport().state(track).flags & kTrackStateCueApplied) == 0) {
        LyN::World::Objects& world = event.owner()->world();
        LyN::Sound::System* sound = world.eventSound();
        player_ =
            std::make_unique<LyN::Bink::Player>(world.library(), videoCue.clipKey, sound ? &sound->mixer() : nullptr);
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
    const auto soundTrack =
        std::find_if(file.sounds.begin(), file.sounds.end(),
                     [track](const EventSoundTrack& candidate) { return candidate.trackIndex == track; });

    if (soundTrack == file.sounds.end() || cue >= soundTrack->cues.size()) return;

    LyN::Sound::System* sound = event.owner()->world().eventSound();
    if (!sound) return;

    const EventSoundCue& soundCue = soundTrack->cues[cue];
    const size_t mark = cue + 1;

    // A cue without a resource stops what plays and takes the slot
    if (!soundCue.resourceKey) {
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

        instance_ = sound->play(soundCue.resourceKey, soundCue.slibType, params);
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
    if (instance_ && timePasses) {
        if (const std::optional<f32> position = sound->playPosition(instance_))
            event.transport().stateMutable(track).cueTime = *position;
    }

    if (instance_ && target) sound->setPosition(instance_, target->posGet());
}

void SoundTrack::stop(EventModifier& event) {
    if (!event.owner()) return;

    if (LyN::Sound::System* sound = event.owner()->world().eventSound(); sound && instance_) sound->stop(instance_);
    instance_ = 0;
    slotCue_ = 0;
}

}  // namespace LyN::Events
