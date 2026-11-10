#include "eve/transport.h"

#include <algorithm>
#include <cmath>

namespace eve {

zd_EventCueScale& zd_eventCueScale() {
    static zd_EventCueScale scale;  // DAT_00DAD3B8, DAT_00DAD3BC
    return scale;
}

EventTransport::EventTransport(const EventTimeline& timeline) : timeline_(timeline), states_(timeline.tracks.size()) {
    reset();
}

void EventTransport::reset() {
    for (size_t i = 0; i < states_.size(); ++i) {
        states_[i] = {};
        const EventTrackRef& track = timeline_.tracks[i];
        // 0x6FF6B0: reset to cue zero and copy the track's play-on-load bit.
        if (track.flags & 0x100) states_[i].flags |= 1;
        if (!track.cues.empty()) {
            const u32 next = track.cues.size() > 1 ? track.cues[1].frame : track.durationFrames;
            states_[i].cueDuration = f32(next) * timeline_.frameDelay;
        }
    }
}

void EventTransport::playAll() {
    for (TrackState& state : states_) state.flags |= 1; // EVE_PlayAll, 0x772760
}

void EventTransport::playTrack(size_t track) {
    if (track < states_.size()) states_[track].flags |= 1; // EVE_PlayTrack, 0x772920
}

bool EventTransport::running(size_t track) const {
    return track < states_.size() && !(timeline_.tracks[track].flags & 0x1000) &&
           (states_[track].flags & 1); // EVE_IsTrackRunning, 0x7725C0
}

void EventTransport::stopTrack(size_t track, const StopTrack& stop) {
    if (track >= states_.size()) return;
    states_[track].flags &= ~u16(1); // track vt+0x54 -> 0x83C8E0
    if (stop) stop(track);
}

void EventTransport::stopAll(const StopTrack& stop) {
    for (size_t i = 0; i < states_.size(); ++i) stopTrack(i, stop); // 0x773DA0
}

void EventTransport::seekTrack(size_t trackIndex, f32 seconds) {
    if (trackIndex >= states_.size()) return;
    const EventTrackRef& track = timeline_.tracks[trackIndex];
    TrackState& state = states_[trackIndex];
    if (track.cues.empty()) return;
    const f32 duration = f32(track.durationFrames) * timeline_.frameDelay;
    if (duration > 0) {
        if (track.flags & 0x200) {
            seconds = std::fmod(seconds, duration);
            if (seconds < 0) seconds += duration;
        } else seconds = std::clamp(seconds, 0.0f, duration);
    }
    state.cueIndex = 0;
    while (size_t(state.cueIndex) + 2 < track.cues.size() &&
           f32(track.cues[size_t(state.cueIndex) + 1].frame) * timeline_.frameDelay <= seconds)
        ++state.cueIndex;
    state.cueTime = seconds - f32(track.cues[state.cueIndex].frame) * timeline_.frameDelay;
    const u32 endFrame = size_t(state.cueIndex) + 1 < track.cues.size()
        ? track.cues[size_t(state.cueIndex) + 1].frame : track.durationFrames;
    state.cueDuration = f32(endFrame - track.cues[state.cueIndex].frame) * timeline_.frameDelay;
    state.flags &= ~u16(4); // 0x795490 makes the reached cue eligible to apply
    if ((track.flags & 0x100) && seconds < duration) state.flags |= 1;
}

void EventTransport::update(f32 dt, const ApplyCue& apply, const StopTrack& stop) {
    // 0x770770 walks the tracks in file order, and each vt+0x34 is 0x791060.
    // That function advances the current cue, invokes vt+0x38, then walks
    // boundaries. The final cue is a terminal marker, not an action.
    for (size_t i = 0; i < states_.size(); ++i) {
        if (!running(i)) continue;
        const EventTrackRef& track = timeline_.tracks[i];
        TrackState& state = states_[i];
        // 0x770770 only advances a track whose cue count (the track's vt+0x4C, 0x840D50: its +0x30 count) isn't
        // zero: an empty track keeps the running flag it was given (EVE_PlayAll, the play-on-load bit) for good, so
        // EVE_IsTrackRunning stays true for it. The crows' and rats' events (CineEVT_RTC_raven02, 08, 11, 12 of the
        // supermarket) have an empty position track as their track 0, the one ActivatorEvent::trackFinished
        // (0x1014E0B0) watches: they stay in their event state, and their other tracks play
        if (track.cues.empty()) continue;
        if (track.cues.size() < 2) { stopTrack(i, stop); continue; }
        f32 left = std::max(dt, 0.0f);
        size_t transitions = 0;
        while (running(i)) {
            if (++transitions > track.cues.size() + 1) break;
            const f32 room = std::max(0.0f, state.cueDuration - state.cueTime);
            const f32 step = std::min(left, room);
            state.cueTime += step;
            left -= step;
            const EventCueRef& cue = track.cues[state.cueIndex];
            const f32 fraction = state.cueDuration > 0 ? state.cueTime / state.cueDuration : 0.0f;
            zd_eventCueScale().fraction = fraction;  // DAT_00DAD3BC
            if (!(cue.flags & 6) && (!(cue.flags & 8) || !(state.flags & 4))) {
                if (apply) apply(i, state.cueIndex, fraction);
                state.flags |= 4;
            }
            if (state.cueTime < state.cueDuration - 0.0001f) break;
            if (size_t(state.cueIndex) + 2 < track.cues.size()) {
                ++state.cueIndex;
            } else if (track.flags & 0x200) {
                state.cueIndex = 0;
                state.flags |= 1;
            } else {
                stopTrack(i, stop);
                break;
            }
            state.cueTime = 0;
            const size_t next = size_t(state.cueIndex) + 1;
            state.cueDuration = f32(track.cues[next].frame - track.cues[state.cueIndex].frame) * timeline_.frameDelay;
            state.flags &= ~u16(4); // 0x83D0A0 on entering the next cue
        }
    }
}

}  // namespace eve
