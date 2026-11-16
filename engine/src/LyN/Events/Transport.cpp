#include "Events/Transport.h"

#include <algorithm>
#include <cmath>

namespace LyN::Events {

EventCueScale& eventCueScale() {
    static EventCueScale scale;  // DAT_00DAD3B8, DAT_00DAD3BC
    return scale;
}

EventTransport::EventTransport(const EventTimeline& timeline) : timeline_(timeline), states_(timeline.tracks.size()) {
    reset();
}

void EventTransport::reset() {
    for (size_t i = 0; i < states_.size(); ++i) {
        states_[i] = {};
        master_.reset();
        clock_ = 0;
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
        } else
            seconds = std::clamp(seconds, 0.0f, duration);
    }

    state.cueIndex = 0;
    while (size_t(state.cueIndex) + 2 < track.cues.size() &&
           f32(track.cues[size_t(state.cueIndex) + 1].frame) * timeline_.frameDelay <= seconds)
        ++state.cueIndex;
    state.cueTime = seconds - f32(track.cues[state.cueIndex].frame) * timeline_.frameDelay;
    const u32 endFrame = size_t(state.cueIndex) + 1 < track.cues.size() ? track.cues[size_t(state.cueIndex) + 1].frame
                                                                        : track.durationFrames;
    state.cueDuration = f32(endFrame - track.cues[state.cueIndex].frame) * timeline_.frameDelay;
    state.flags &= ~u16(4); // 0x795490 makes the reached cue eligible to apply
    if ((track.flags & 0x100) && seconds < duration) state.flags |= 1;
}

f32 EventTransport::position(size_t trackIndex) const {
    // 0x6FF170: nothing for a list without tracks or a frame delay, or past the tracks; for a track with cues, its current
    // cue's frame (the list's last frame when the index is past the cues) times the frame delay, plus the time into it
    if (timeline_.tracks.empty() || timeline_.frameDelay == 0.0f || trackIndex >= timeline_.tracks.size()) return 0;
    const EventTrackRef& track = timeline_.tracks[trackIndex];
    if (track.cues.empty()) return 0;
    const TrackState& state = states_[trackIndex];
    const u16 frame =
        state.cueIndex < track.cues.size() ? u16(track.cues[state.cueIndex].frame) : u16(track.durationFrames);

    return f32(frame) * timeline_.frameDelay + state.cueTime;
}

f32 EventTransport::advanceTrack(size_t trackIndex, f32 dt, const ApplyCue& apply, const StopTrack& stop) {
    // 0x791060. The cue is applied (vt+0x38) when it is reached, with the flags 2 / 4 / 8 of the cue deciding as in the
    // exe; the time left over carries into the next cue; a negative dt walks back through the cues the same way (0x83D0A0
    // enters a cue, vt+0x50). The last cue is the terminal marker: the track stops there, or loops with flag 0x200.
    // (The fixed-frame-time snapping, DAT_00D93A68 != 0, is not reachable: transport.h.)
    const EventTrackRef& track = timeline_.tracks[trackIndex];
    TrackState& state = states_[trackIndex];
    const bool forward = -0.0001f <= dt;
    const size_t count = track.cues.size();

    auto enter = [&](size_t cue) {  // vt+0x50 (0x83D0A0)
        state.cueIndex = u16(cue);
        state.cueTime = 0;
        const u32 end = cue + 1 < count ? track.cues[cue + 1].frame : track.durationFrames;
        state.cueDuration = f32(end - track.cues[cue].frame) * timeline_.frameDelay;
        state.flags &= ~u16(4);
    };

    f32 left = 0;
    size_t steps = 0;  // (the exe has no bound; a corrupt list of zero-length cues must not hang the host)
    for (;;) {
        left = dt;
        for (;;) {
            if (++steps > (1u << 20)) return left;
            const EventCueRef& cue = track.cues[std::min<size_t>(state.cueIndex, count - 1)];
            if (state.cueTime + left <= state.cueDuration - 0.0001f) {
                if (0.0f <= state.cueTime + left) {
                    state.cueTime += left;
                    left = 0;
                } else {
                    left += state.cueTime;
                    if (std::fabs(left) < 0.0001f) left = 0;
                    state.cueTime = 0;
                }
            } else {
                left -= state.cueDuration - state.cueTime;
                if (left < 0.0001f) left = 0;
                state.cueTime = state.cueDuration;
            }

            const f32 fraction = state.cueDuration == 0.0f ? 0.0f : state.cueTime / state.cueDuration;
            eventCueScale().fraction = fraction;  // DAT_00DAD3BC
            if (!(cue.flags & 6) && (!(cue.flags & 8) || !(state.flags & 4))) {
                if (apply) apply(trackIndex, state.cueIndex, fraction);
                if (state.cueDuration <= state.cueTime && state.cueTime != state.cueDuration)
                    state.cueTime = state.cueDuration;
                state.flags |= 4;
            }

            if (state.flags & 2) break;
            if (left == 0.0f &&
                ((forward && state.cueTime < state.cueDuration - 0.0001f) || (!forward && state.cueTime > 0.0001f)))
                return left;
            if (forward) {
                if (size_t(state.cueIndex) + 2 < count) {
                    enter(size_t(state.cueIndex) + 1);
                } else if (!(track.flags & 0x200)) {
                    state.cueTime = state.cueDuration;
                    stopTrack(trackIndex, stop);
                    return left;
                } else {
                    stopTrack(trackIndex, stop);
                    enter(0);
                    state.flags |= 1;
                }
            } else if (state.cueIndex == 0) {
                if (!(track.flags & 0x200)) {
                    state.cueTime = 0;
                    stopTrack(trackIndex, stop);
                    return left;
                }

                stopTrack(trackIndex, stop);
                enter(count >= 2 ? count - 2 : 0);
                state.cueTime = state.cueDuration;
            } else {
                enter(size_t(state.cueIndex) - 1);
                state.cueTime = state.cueDuration;
            }
        }

        // a cue asked for the whole advance again (flag 2): nothing in the shipped data sets it
        state.flags &= ~u16(2);
    }
}

std::optional<size_t> EventTransport::advanceSoundTrack(f32 dt, const ApplyCue& apply, const StopTrack& stop) {
    // 0x770B90: the first track that runs (not flagged 0x1000, its running bit set, cues), if it is a sound (type 10), is
    // advanced by dt here and the others follow it. (Its state flag 2 branch, which destroys a sound a seek has left
    // behind, is not reachable: nothing sets the flag.)
    for (size_t i = 0; i < states_.size(); ++i) {
        const EventTrackRef& track = timeline_.tracks[i];
        if (!running(i) || track.cues.empty() || track.type != 10) continue;
        advanceTrack(i, dt, apply, stop);
        return i;
    }

    return std::nullopt;
}

void EventTransport::update(f32 dt, const ApplyCue& apply, const StopTrack& stop) {
    // 0x770770 walks the tracks in file order, and each vt+0x34 is 0x791060.
    // That function advances the current cue, invokes vt+0x38, then walks
    // boundaries. The final cue is a terminal marker, not an action.
    master_ = advanceSoundTrack(dt, apply, stop);
    for (size_t i = 0; i < states_.size(); ++i) {
        if (!running(i)) continue;
        const EventTrackRef& track = timeline_.tracks[i];

        // 0x770770 only advances a track whose cue count (the track's vt+0x4C, 0x840D50: its +0x30 count) isn't
        // zero: an empty track keeps the running flag it was given (EVE_PlayAll, the play-on-load bit) for good, so
        // EVE_IsTrackRunning stays true for it. The crows' and rats' events (CineEVT_RTC_raven02, 08, 11, 12 of the
        // supermarket) have an empty position track as their track 0, the one ActivatorEvent::trackFinished
        // (0x1014E0B0) watches: they stay in their event state, and their other tracks play
        if (track.cues.empty()) continue;

        // A track with one cue only: [I] it stops without applying it (the exe applies it first); no shipped track has one
        if (track.cues.size() < 2) {
            stopTrack(i, stop);
            continue;
        }

        if (!master_) {
            advanceTrack(i, std::max(dt, 0.0f), apply, stop);
        } else if (i != *master_) {
            // Slaved to the sound track: the distance to its position. A track ahead of the sound that has already run
            // out is rewound to its start first (the exe's seek, vt+0x3C); one still inside its length is walked back
            f32 soundPosition = position(*master_);
            f32 own = position(i);
            if (soundPosition - own < 0.0f) {
                const f32 length = f32(u16(track.durationFrames)) * timeline_.frameDelay;
                if (length <= own) {
                    own = 0;
                    seekTrack(i, 0.0f);
                }
            }

            advanceTrack(i, soundPosition - own, apply, stop);
        }
    }

    if (master_)
        clock_ = position(*master_);
    else
        clock_ += dt;
}

}  // namespace LyN::Events
