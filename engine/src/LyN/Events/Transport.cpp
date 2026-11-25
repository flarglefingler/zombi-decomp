#include "Events/Transport.h"

#include <algorithm>
#include <cmath>

// Transport (source): the clock of an event's tracks, in seconds and cues (Events/Transport.h).
//   eventCueScale     the two globals the exe sets while a track applies a cue (DAT_00DAD3B8, DAT_00DAD3BC)
//   EventTransport    the run state per track: play, stop, seek, position, and the advance through the cues that
//                     calls the track's apply for each cue reached; update() walks the tracks and slaves them to
//                     the first sound track
// Was: Transport.h / Transport.cpp (the name is kept).

namespace LyN::Events {

namespace {

// A track's flags (EventTrackRef::flags)
constexpr u16 kTrackPlayOnLoad = 0x100;   // 0x6FF6B0: the track starts running when it is reset
constexpr u16 kTrackLoops = 0x200;        // the track starts over after its last cue, and wraps a seek
constexpr u16 kTrackNeverRuns = 0x1000;  // [I] never counts as running (EVE_IsTrackRunning 0x7725C0, 0x770B90)

// A track's run state flags (TrackState::flags): the 0x1c-byte run state's bits
constexpr u16 kStateRunning = 1;      // bit 0: set by EVE_PlayAll, EVE_PlayTrack and the play-on-load bit
constexpr u16 kStateRepeatAdvance = 2;  // a cue asked for the whole advance again (no shipped data sets it)
constexpr u16 kStateCueApplied = 4;  // bit 2: set after a cue is applied (0x791060); cleared on entering a cue

// A cue's flags (EventCueRef::flags), as 0x791060 tests them
constexpr u16 kCueNoApplyMask = 6;  // [I] bits 1 and 2 (flags 2 / 4): the cue is not applied
constexpr u16 kCueApplyOnce = 8;  // [I] flag 8: the cue is applied only while the state's applied bit is clear

constexpr u8 kSoundTrackType = 10;  // a sound track (0x788130), the one the others are slaved to (0x770B90)

constexpr f32 kTimeEpsilon = 0.0001f;  // the exe's tolerance on cue times and the remaining time (0x791060)

// (the exe has no bound; a corrupt list of zero-length cues must not hang the host)
constexpr size_t kMaxCueSteps = 1u << 20;

}  // namespace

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
        if (track.flags & kTrackPlayOnLoad) states_[i].flags |= kStateRunning;

        if (!track.cues.empty()) {
            const u32 next = track.cues.size() > 1 ? track.cues[1].frame : track.durationFrames;
            states_[i].cueDuration = f32(next) * timeline_.frameDelay;
        }
    }
}

void EventTransport::playAll() {
    for (TrackState& state : states_) state.flags |= kStateRunning;  // EVE_PlayAll, 0x772760
}

void EventTransport::playTrack(size_t track) {
    if (track < states_.size()) states_[track].flags |= kStateRunning;  // EVE_PlayTrack, 0x772920
}

bool EventTransport::running(size_t track) const {
    return track < states_.size() && !(timeline_.tracks[track].flags & kTrackNeverRuns) &&
           (states_[track].flags & kStateRunning);  // EVE_IsTrackRunning, 0x7725C0
}

void EventTransport::stopTrack(size_t track, const StopTrack& stop) {
    if (track >= states_.size()) return;

    states_[track].flags &= ~kStateRunning;  // track vt+0x54 -> 0x83C8E0
    if (stop) stop(track);
}

void EventTransport::stopAll(const StopTrack& stop) {
    for (size_t i = 0; i < states_.size(); ++i) stopTrack(i, stop);  // 0x773DA0
}

void EventTransport::seekTrack(size_t trackIndex, f32 seconds) {
    if (trackIndex >= states_.size()) return;

    const EventTrackRef& track = timeline_.tracks[trackIndex];
    TrackState& state = states_[trackIndex];
    if (track.cues.empty()) return;

    const f32 duration = f32(track.durationFrames) * timeline_.frameDelay;
    if (duration > 0) {
        if (track.flags & kTrackLoops) {
            seconds = std::fmod(seconds, duration);
            if (seconds < 0) seconds += duration;
        } else {
            seconds = std::clamp(seconds, 0.0f, duration);
        }
    }

    state.cueIndex = 0;
    while (size_t(state.cueIndex) + 2 < track.cues.size() &&
           f32(track.cues[size_t(state.cueIndex) + 1].frame) * timeline_.frameDelay <= seconds)
        ++state.cueIndex;

    state.cueTime = seconds - f32(track.cues[state.cueIndex].frame) * timeline_.frameDelay;

    const u32 endFrame = size_t(state.cueIndex) + 1 < track.cues.size() ? track.cues[size_t(state.cueIndex) + 1].frame
                                                                        : track.durationFrames;
    state.cueDuration = f32(endFrame - track.cues[state.cueIndex].frame) * timeline_.frameDelay;
    state.flags &= ~kStateCueApplied;  // 0x795490 makes the reached cue eligible to apply

    if ((track.flags & kTrackPlayOnLoad) && seconds < duration) state.flags |= kStateRunning;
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

// 0x791060 is one routine in the exe and stays whole here (its exits share the track state and the cue loop).
f32 EventTransport::advanceTrack(size_t trackIndex, f32 dt, const ApplyCue& apply, const StopTrack& stop) {
    // 0x791060. The cue is applied (vt+0x38) when it is reached, with the flags 2 / 4 / 8 of the cue deciding as in the
    // exe; the time left over carries into the next cue; a negative dt walks back through the cues the same way (0x83D0A0
    // enters a cue, vt+0x50). The last cue is the terminal marker: the track stops there, or loops with flag 0x200.
    // (The fixed-frame-time snapping, DAT_00D93A68 != 0, is not reachable: transport.h.)
    const EventTrackRef& track = timeline_.tracks[trackIndex];
    TrackState& state = states_[trackIndex];
    const bool forward = -kTimeEpsilon <= dt;
    const size_t count = track.cues.size();

    auto enter = [&](size_t cue) {  // vt+0x50 (0x83D0A0)
        state.cueIndex = u16(cue);
        state.cueTime = 0;

        const u32 end = cue + 1 < count ? track.cues[cue + 1].frame : track.durationFrames;
        state.cueDuration = f32(end - track.cues[cue].frame) * timeline_.frameDelay;
        state.flags &= ~kStateCueApplied;
    };

    f32 left = 0;
    size_t steps = 0;  // (the exe has no bound; a corrupt list of zero-length cues must not hang the host)
    for (;;) {
        left = dt;
        for (;;) {
            if (++steps > kMaxCueSteps) return left;

            const EventCueRef& cue = track.cues[std::min<size_t>(state.cueIndex, count - 1)];

            // Spend the remaining time inside the current cue, or run it out and carry the rest
            if (state.cueTime + left <= state.cueDuration - kTimeEpsilon) {
                if (0.0f <= state.cueTime + left) {
                    state.cueTime += left;
                    left = 0;
                } else {
                    left += state.cueTime;
                    if (std::fabs(left) < kTimeEpsilon) left = 0;
                    state.cueTime = 0;
                }
            } else {
                left -= state.cueDuration - state.cueTime;
                if (left < kTimeEpsilon) left = 0;
                state.cueTime = state.cueDuration;
            }

            // Apply the cue with how far into it the track is
            const f32 fraction = state.cueDuration == 0.0f ? 0.0f : state.cueTime / state.cueDuration;
            eventCueScale().fraction = fraction;  // DAT_00DAD3BC
            if (!(cue.flags & kCueNoApplyMask) && (!(cue.flags & kCueApplyOnce) || !(state.flags & kStateCueApplied))) {
                if (apply) apply(trackIndex, state.cueIndex, fraction);

                if (state.cueDuration <= state.cueTime && state.cueTime != state.cueDuration)
                    state.cueTime = state.cueDuration;

                state.flags |= kStateCueApplied;
            }

            if (state.flags & kStateRepeatAdvance) break;

            // Stop here when the time is spent inside the cue
            if (left == 0.0f && ((forward && state.cueTime < state.cueDuration - kTimeEpsilon) ||
                                 (!forward && state.cueTime > kTimeEpsilon)))
                return left;

            // Otherwise step into the next cue (backwards for a negative dt)
            if (forward) {
                if (size_t(state.cueIndex) + 2 < count) {
                    enter(size_t(state.cueIndex) + 1);
                } else if (!(track.flags & kTrackLoops)) {
                    state.cueTime = state.cueDuration;
                    stopTrack(trackIndex, stop);

                    return left;
                } else {
                    stopTrack(trackIndex, stop);
                    enter(0);
                    state.flags |= kStateRunning;
                }
            } else if (state.cueIndex == 0) {
                if (!(track.flags & kTrackLoops)) {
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
        state.flags &= ~kStateRepeatAdvance;
    }
}

std::optional<size_t> EventTransport::advanceSoundTrack(f32 dt, const ApplyCue& apply, const StopTrack& stop) {
    // 0x770B90: the first track that runs (not flagged 0x1000, its running bit set, cues), if it is a sound (type 10), is
    // advanced by dt here and the others follow it. (Its state flag 2 branch, which destroys a sound a seek has left
    // behind, is not reachable: nothing sets the flag.)
    for (size_t i = 0; i < states_.size(); ++i) {
        const EventTrackRef& track = timeline_.tracks[i];
        if (!running(i) || track.cues.empty() || track.type != kSoundTrackType) continue;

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

        // (A track with one cue goes through advanceTrack like the others: 0x791060 applies the cue first, then finds no
        // next cue and stops the track, 0x770770 having no test of its own for it; no shipped track has one)
        if (!master_) {
            advanceTrack(i, std::max(dt, 0.0f), apply, stop);
        } else if (i != *master_) {
            // Slaved to the sound track: the distance to its position. A track ahead of the sound that has already run
            // out is rewound to its start first (the exe's seek, vt+0x3C); one still inside its length is walked back
            f32 soundPosition = position(*master_);
            f32 ownPosition = position(i);
            if (soundPosition - ownPosition < 0.0f) {
                const f32 trackLength = f32(u16(track.durationFrames)) * timeline_.frameDelay;
                if (trackLength <= ownPosition) {
                    ownPosition = 0;
                    seekTrack(i, 0.0f);
                }
            }

            advanceTrack(i, soundPosition - ownPosition, apply, stop);
        }
    }

    if (master_)
        clock_ = position(*master_);
    else
        clock_ += dt;
}

}  // namespace LyN::Events
