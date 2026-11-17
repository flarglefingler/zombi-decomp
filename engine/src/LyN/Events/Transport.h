#pragma once

#include <functional>
#include <optional>
#include <vector>

#include "Gear/Types.h"
#include "Events/TrackList.h"

// Transport (header): the clock of an event's tracks.
//   EventCueScale     the two globals the exe sets while a track applies a cue (eventCueScale())
//   EventTransport    the per-track run state of an event modifier: play, stop, seek, position and the advance
//                     through the cues, slaved to the first sound track
// Was: Transport.h (the name is kept).

namespace LyN::Events {

// DAT_00DAD3B8 and DAT_00DAD3BC: set while an event modifier applies its tracks (0x770770, and
// 0x7706F0's), and the fraction of its current cue a track has reached (cue time / cue duration,
// 0x791060, before the cue's vt+0x38). OBJ_RotateLocal (0x6D1A00), OBJ_RotateGlobal (0x6D1500),
// OBJ_RotateAroundLocalAxis (0x6D1040) and 0x710CF0 scale their angles by it while it's set, so a
// track's script turns an object by its step spread over its cue.
struct EventCueScale {
    bool applying = false;
    f32 fraction = 0;
};

EventCueScale& eventCueScale();

// The per-instance transport behind the .eve modifier's +0x38 state array.
// 0x6FF6B0 starts tracks whose serialized flags include 0x100; EVE_PlayAll
// (0x772760) and EVE_PlayTrack (0x772920) set bit 0 of the corresponding
// 0x1c-byte run state. 0x791060 advances cues and sets bit 2 after applying a
// cue, while 0x795490 seeks within a track. The callback is the track's
// vt+0x38 operation, so all track families share this timing.
//
// The sound clock (0x770B90, 0x770770, 0x6FF170): while the event has a running sound track (type 10) the first
// of them is advanced first, and every other track is advanced by the distance from its own position to that
// track's, not by dt. The sound track's own cue time is the sound's playback position (its apply, Events/Tracks/Track.h),
// so the picture, the cameras and the scripts keep step with the audio the player hears whatever the frame time.
// (The exe skips this only when a fixed frame time was given on its command line, DAT_00D93A68 != 0; the retail game
// never sets it and the host has no such option, so the slaving is always on.)
class EventTransport {
public:
    struct TrackState {
        f32 cueTime = 0;
        u16 cueIndex = 0;
        u16 flags = 0;
        f32 cueDuration = 0;
    };

    using ApplyCue = std::function<void(size_t track, size_t cue, f32 fraction)>;
    using StopTrack = std::function<void(size_t track)>;

    explicit EventTransport(const EventTimeline& timeline);
    void reset();
    void playAll();
    void playTrack(size_t track);
    void stopAll(const StopTrack& stop);
    void stopTrack(size_t track, const StopTrack& stop);
    void seekTrack(size_t trackIndex, f32 seconds);

    // 0x770770: every running track advanced by dt, or slaved to the first running sound track (above)
    void update(f32 dt, const ApplyCue& apply, const StopTrack& stop);

    // 0x791060 (the track's vt+0x34): the track advanced by dt seconds, backwards when dt is negative (the cues passed
    // are applied on the way, each once per visit); returns the time left over when it stopped
    f32 advanceTrack(size_t trackIndex, f32 dt, const ApplyCue& apply, const StopTrack& stop);

    // 0x6FF170: where the track is, in seconds (its current cue's start plus the time into it); 0 for an empty one
    f32 position(size_t trackIndex) const;

    // The event's clock (+0x2C): dt added each update, or the sound track's position while there is one
    f32 clock() const { return clock_; }

    // The track slaved to this update (+0x1C), or none: the first running sound track
    std::optional<size_t> soundTrack() const { return master_; }
    bool running(size_t track) const;
    const TrackState& state(size_t track) const { return states_.at(track); }

    // The sound track's apply sets its cue time to the playback position (0x839CD0)
    TrackState& stateMutable(size_t track) { return states_.at(track); }
    size_t size() const { return states_.size(); }

private:
    const EventTimeline& timeline_;
    std::vector<TrackState> states_;
    std::optional<size_t> master_;
    f32 clock_ = 0;

    // 0x770B90: the first running sound track, advanced by dt; none when there is no such track
    std::optional<size_t> advanceSoundTrack(f32 dt, const ApplyCue& apply, const StopTrack& stop);
};

}  // namespace LyN::Events
