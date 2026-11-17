#pragma once

#include <optional>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "Resource/ResourceContainer.h"

// Object event tracks: an object's .eve component (role 13) points at a track list (.tre, tag
// TRE_, loaded by 0x70C200 up to version 0x24). A track holds timed events; a type-1 track's
// events (0x790E40, 0x839340) each run a small compiled AI script when the track reaches them
// (0x791060, from the per-object update 0x770770). Type-1 scripts, type-10
// sounds and type-24 Bink tracks have typed views of the common sequential parser below.
// An unsupported serializer fails rather than scanning for a plausible track header.
namespace LyN::Events {

struct EventSpin {
    Gear::Vec3 step;  // radians about the local X, Y and Z axes per loop, applied in that order
    f32 period = 0;   // seconds per loop: the events' frame delays x the list's m_FrameDelay
};

// Type 0x18 of a TRE_ list: 0x791590 -> 0x795880, serialized at 0x796680.
// Each event is 0x14 bytes in memory but twelve bytes on disk (0x7965D0):
// flags, frame delay, a Bink reference and a dummy word. The frame delay is
// applied after that event begins (0x839230).
struct EventVideoCue {
    u32 clipKey = 0;
    u32 frame = 0;
    u16 flags = 0;
};

struct EventVideoTrack {
    u32 trackIndex = 0;  // position in the TRE_'s ordered track list (0x70C200)
    u32 objectIndex = 0;
    u16 flags = 0;
    bool fullScreen = false;
    u32 targetKey = 0;  // m_ref.m_key: a .tex for an in-world screen; zero for a full-screen event
    u32 videoTarget = 0;  // m_videoTarget enum, after m_fullScreen
    f32 frameDelay = 0;
    u32 durationFrames = 0;
    std::vector<EventVideoCue> cues;
};

// Sound track type 10 (0x791590 -> 0x788130, serialized by 0x790E40 and
// 0x839B80). The SLib type is in each cue, not inferred from its extension:
// for example the intro plays a type-3 .set and a type-5 .smx at frame zero.
struct EventSoundCue {
    u32 resourceKey = 0;
    u32 frame = 0;
    u32 slibType = 0;
    u16 flags = 0;
};

struct EventSoundTrack {
    u32 trackIndex = 0;
    u32 objectIndex = 0;
    u16 flags = 0;
    f32 frameDelay = 0;
    u32 durationFrames = 0;
    std::vector<EventSoundCue> cues;
};

// Type-1 AI-script cues (0x839340): the serialized word count is retained as
// the first word in memory; the following words are bytecode for 0x839450.
// The zero-count terminal cue is retained because it determines duration.
struct EventScriptCue {
    u32 frame = 0;
    u16 flags = 0;
    std::vector<u32> words;
};

struct EventScriptTrack {
    u32 trackIndex = 0;
    u32 objectIndex = 0;
    u16 flags = 0;
    f32 frameDelay = 0;
    u32 durationFrames = 0;
    std::vector<EventScriptCue> cues;
};

// 0x70C200's ordered track list, including tracks that do not carry video.
// Payload offsets are in the TRE_ data section, so the resource must outlive
// this view. The per-type runtime uses these exact serialized cue boundaries.
struct EventCueRef {
    u16 flags = 0;
    u32 frame = 0;
    size_t payload = 0;
    size_t payloadSize = 0;
};

struct EventTrackRef {
    u32 objectIndex = 0;
    u8 type = 0;
    u8 specFlags = 0;
    u16 flags = 0;
    u32 channel = 0;
    u8 skeleton = 0;
    u32 modifier = 0;
    u32 param1 = 0;
    u32 param2 = 0;
    u32 durationFrames = 0;
    size_t metadata = 0;
    size_t metadataSize = 0;
    std::vector<EventCueRef> cues;
};

struct EventTimeline {
    u32 flags = 0;
    f32 frameDelay = 0;
    std::vector<EventTrackRef> tracks;
};

// Type-12 camera order, type 1 (0x845750 -> 0x844160). The shipped CINA
// camera lists use version 1, interpolation version 2 and linear channels.
// A type-0 cue is a terminal marker and yields no value.
struct EventCameraValue {
    Gear::Vec3 rotationDegrees;
    Gear::Vec3 position;
    f32 focal = 0;
    u8 flags = 0;
    u32 rotationType[3] = {};  // per axis: 1 linear, 2 hold, 3 cubic (0x6FE7E0, 0x6FE890)
    f32 rotationParam0[3] = {};  // per axis: the first interpolation parameter
    f32 rotationParam1[3] = {};  // per axis: the second interpolation parameter
    u32 focalType = 0;
    f32 focalParam0 = 0;
    f32 focalParam1 = 0;
    u32 translationSplineType = 0;
    std::vector<Gear::Vec3> translationControls;
};

std::optional<EventCameraValue> eventCameraValue(const LyN::Resource::Resource& trackList, const EventCueRef& cue);

std::optional<EventTimeline> parseEventTimeline(const LyN::Resource::Resource& trackList);

// Decodes the ordered tracks sequentially through their v0x24 serializers,
// including variable CHUK stocks and camera events. An unsupported variant
// yields no tracks; no marker scan can conceal a bad boundary.
std::vector<EventVideoTrack> parseEventVideoTracks(const LyN::Resource::Resource& trackList,
                                                   const LyN::BigFile::Library& library);
std::vector<EventSoundTrack> parseEventSoundTracks(const LyN::Resource::Resource& trackList,
                                                   const LyN::BigFile::Library& library);
std::vector<EventScriptTrack> parseEventScriptTracks(const LyN::Resource::Resource& trackList);

// The spin a track list describes, or nothing when it does anything else. Throws core::LoadError
// on a malformed list.
std::optional<EventSpin> parseEventSpin(const LyN::Resource::Resource& trackList);

}  // namespace LyN::Events
