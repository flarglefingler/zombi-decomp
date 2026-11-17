#pragma once

#include <memory>

#include "Gear/Types.h"

// The base of an event's tracks and the track types that need no data of their own:
//   EventTrack      the base class: one object per track of an event's list, with the two virtual calls
//                   the transport makes (apply a cue, stop), and the factory that builds them by type
//   ActionTrack     type 13, selects an action on the bound object
//   ParameterTrack  types 7, 8, 9, sets a parameter of one of the bound object's modifiers
//   ScriptTrack     type 1, runs a cue's compiled SCR words
//   TriggerTrack    types 21 and 22, a dialogue or a trigger stock
//   VideoTrack      type 24, plays a Bink clip
//   SoundTrack      type 10, plays a sound
// Was: Track.h (the base EventTrack and the factory), action.h (ActionTrack), parameter.h (ParameterTrack),
// script.h (ScriptTrack), trigger.h (TriggerTrack), video.h (VideoTrack), sound.h (SoundTrack), all folded into
// this file in wave 5 (docs/after-finishing/target-structure.csv). The other track types have files of their own
// (transform.h, camera_order.h, TracksAnimation.h, snapshot.h, cina.h). Specs: docs/formats/video.md (types 24
// and 7 to 9), docs/formats/animation.md.

namespace LyN::Events {

class EventModifier;
struct EventTrackRef;

}  // namespace LyN::Events

namespace LyN::Bink {

class Player;
struct Frame;

}  // namespace LyN::Bink

// An event's tracks: one object per track of its list, of the class its type names (the factory
// 0x791590), each applying the cue the transport reaches (vt+0x38) and cleaning up when the track
// stops (vt+0x54). The types: 1 SCR words (script.h), 2 / 3 / 14 a position, a quaternion or Euler
// angles (transform.h), 7 / 8 / 9 a parameter of a modifier (parameter.h), 10 a sound (sound.h),
// 11 a comment (nothing: 0x61DAC0), 12 a camera order (camera_order.h), 17 an animation with its
// signals (animation.h), 20 a snapshot (snapshot.h), 21 / 22 a dialogue or a trigger (trigger.h),
// 23 a nested CINA (cina.h), 24 a Bink video (video.h). Any other type the list's parser reads does nothing here.
namespace LyN::Events {

class EventTrack {
public:
    virtual ~EventTrack() = default;

    // vt+0x38: the cue `cue` of track `track` reached `fraction` of its duration
    virtual void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
        (void)event;
        (void)track;
        (void)cue;
        (void)fraction;
    }

    // vt+0x54: the track stopped (the transport's 0x83C8E0)
    virtual void stop(EventModifier& event) { (void)event; }

    // A video track's current frame for the renderer, none for the other types
    virtual const LyN::Bink::Frame* videoFrame() const { return nullptr; }
};

// 0x791590: a track of the type its reference names
std::unique_ptr<EventTrack> makeEventTrack(const EventTrackRef& ref);

// Type 13 selects an action on the bound ACT component (0x83CB70).
class ActionTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

// Types 7, 8 and 9, a parameter (0x83C3F0, cues 0x83C140): a float, a colour or a vector a cue
// gives, held (cue flag 0x10), interpolated toward the next cue's (linear, or with flag 0x20 the
// cubic Bézier through the cue's two control points, 0x6FE890) and set on a modifier of the bound
// object (the track's u32_Modifier: bit 0 there is one, its class in bits 17 and up, its rank in
// bits 1-15; the object's modifier of that class and rank, 0x6FE970 -> 0x6339A0) through its
// vt+0x80 MDF_Setf (u32_Param1 the parameter). The Safe House's generator events set the room's
// render-parameter volume's precomputed-light groups this way. [I] Only the float (type 7) is set:
// the colour's (vt+0x7C) and the vector's (vt+0x84) aren't mirrored, nor cue flag 0x100's
// curve over the fraction (a fixed curve from (0, 0) to (1, 1)) (docs/deviations.md T170).
class ParameterTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

// Type 1, SCR words (0x839450): each cue's compiled words run with the track's bound object as the
// frame's object, as an .efc's do (Script/Evaluator.h), with no "me" modifier.
class ScriptTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

// Type 22, a trigger (0x83B340 -> 0x700CD0: the cue's reflected ai::Trigger stock run), and type
// 21, a dialogue (0x841960: the metadata's optional trigger, after 0x463890 delivers the cue's OLI
// line). Both stocks use 0x7AC550's KUHC framing; the DLL registered the ai::Trigger executor with
// the class registry at its start.
class TriggerTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

// Type 24 (0x18), a Bink video (0x795880): 0x796900 advances the cue's clip until the cue changes
// and 0x796ED0 closes it when the track stops; its frame goes to the track's texture, or the full
// screen (EventVideoFrame).
class VideoTrack final : public EventTrack {
public:
    VideoTrack();
    ~VideoTrack() override;
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
    void stop(EventModifier& event) override;
    const LyN::Bink::Frame* videoFrame() const override;

private:
    std::unique_ptr<LyN::Bink::Player> player_;
    f32 cueTime_ = 0;
};

// Type 10, a sound (0x839CD0): each cue's resource handed to SLib with its type, at the bound
// object when that isn't the event's own; stopped when the resource changes or the track stops
// (vt+0x54, 0x83A030). The track keeps one slot (the state's +0x18: the instance and the cue it was
// started for), so a cue's sound starts once however often the cue is applied, and a finished sound is
// not started again.
//
// The sound clock (SA-020): while the sound plays and the frame time isn't zero, the track's cue time
// is the instance's playback position (slib::ai vt+0x7C), not what dt added to it, so the track, and
// through EventTransport::update every other track of the event, runs at the pace the audio is played.
// A sound that has not started yet (its wave still loading, a delay) holds the event at its start; a
// paused one holds it where it is; one that has ended lets the track carry on by dt.
class SoundTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
    void stop(EventModifier& event) override;

private:
    u32 instance_ = 0;    // the slot's instance (+0)
    size_t slotCue_ = 0;  // the slot's cue (+4): the cue index plus one, 0 for none
};

}  // namespace LyN::Events
