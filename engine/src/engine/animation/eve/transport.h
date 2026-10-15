#pragma once

#include <functional>
#include <vector>

#include "core/types.h"
#include "eve/track_list.h"

namespace eve {

// DAT_00DAD3B8 and DAT_00DAD3BC: set while an event modifier applies its tracks (0x770770, and
// 0x7706F0's), and the fraction of its current cue a track has reached (cue time / cue duration,
// 0x791060, before the cue's vt+0x38). OBJ_RotateLocal (0x6D1A00), OBJ_RotateGlobal (0x6D1500),
// OBJ_RotateAroundLocalAxis (0x6D1040) and 0x710CF0 scale their angles by it while it's set, so a
// track's script turns an object by its step spread over its cue.
struct zd_EventCueScale {
    bool applying = false;
    f32 fraction = 0;
};
zd_EventCueScale& zd_eventCueScale();

// The per-instance transport behind the .eve modifier's +0x38 state array.
// 0x6FF6B0 starts tracks whose serialized flags include 0x100; EVE_PlayAll
// (0x772760) and EVE_PlayTrack (0x772920) set bit 0 of the corresponding
// 0x1c-byte run state. 0x791060 advances cues and sets bit 2 after applying a
// cue, while 0x795490 seeks within a track. The callback is the track's
// vt+0x38 operation, so all track families share this timing.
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
    void seekTrack(size_t track, f32 seconds);
    void update(f32 dt, const ApplyCue& apply, const StopTrack& stop);
    bool running(size_t track) const;
    const TrackState& state(size_t track) const { return states_.at(track); }
    size_t size() const { return states_.size(); }

private:
    const EventTimeline& timeline_;
    std::vector<TrackState> states_;
};

}  // namespace eve
