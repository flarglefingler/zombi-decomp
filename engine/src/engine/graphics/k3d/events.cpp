#include "k3d/events.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <vector>

namespace k3d {

namespace {

f32 asFloat(u32 v) {
    f32 f;
    std::memcpy(&f, &v, 4);
    return f;
}

bool hasExtension(const std::string& name, const char* extension) {
    const size_t n = std::strlen(extension);
    if (name.size() < n) return false;
    for (size_t i = 0; i < n; ++i)
        if (std::tolower(static_cast<unsigned char>(name[name.size() - n + i])) != extension[i]) return false;
    return true;
}

struct TrackHeader {
    size_t start;
    u16 count;
    u8 type;
    EventTrackRef track;
};

std::vector<TrackHeader> trackHeaders(const res::Resource& resource) {
    if (resource.tag() != "TRE_" && resource.tag() != "CINA") return {};
    if (resource.version() != 0x24) return {};  // the shipped Bink event lists; 0x70C200
    const auto data = resource.data();
    if (data.size() < 12) return {};
    const u32 trackCount = core::readU32(data.data());
    if (!trackCount || trackCount > 1024 || !(core::readF32(data.data() + 8) > 0)) return {};

    // 0x70C200 reads tracks sequentially through 0x791590. The common 27-byte
    // header and 32-byte editor tail are 0x790E40; type 24 uses 0x796680,
    // type 21 uses 0x8415D0, and type 2 uses 0x83F610. Every Bink-referencing
    // TRE_ in the shipped data is version 0x24 and ends exactly after its final
    // track. Do not look for plausible header bytes inside a cue's payload.
    std::vector<TrackHeader> headers;
    size_t pos = 12;
    auto skip = [&](size_t bytes) -> bool {
        if (bytes > data.size() - pos) return false;
        pos += bytes;
        return true;
    };
    // 0x7AC550 reads a CHUK archive: 16-byte header and the low 31 bits of
    // its size word at +8. The high bit is the archive's storage flag.
    auto chunk = [&]() -> bool {
        if (pos + 16 > data.size() || core::readU32(data.data() + pos) != 0x4348554b) return false;
        return skip(16u + (core::readU32(data.data() + pos + 8) & 0x7fffffffu));
    };
    for (u32 index = 0; index < trackCount; ++index) {
        if (pos + 27 > data.size()) return {};
        const size_t start = pos;
        const u16 count = core::readU16(data.data() + pos + 4);
        const u8 type = data[pos + 6];
        // 0x70C200 serializes this as u16_NumEvents with no 256-cue cap;
        // the evacuation's Shot55 CINA alone has 294 camera cues.
        headers.push_back({start, count, type, {}});
        EventTrackRef& track = headers.back().track;
        track.objectIndex = core::readU32(data.data() + start);
        track.type = type;
        track.specFlags = data[start + 7];
        track.flags = core::readU16(data.data() + start + 8);
        track.channel = core::readU32(data.data() + start + 10);
        track.skeleton = data[start + 14];
        track.modifier = core::readU32(data.data() + start + 15);
        track.param1 = core::readU32(data.data() + start + 19);
        track.param2 = core::readU32(data.data() + start + 23);
        pos += 27;
        u32 frame = 0;
        for (u16 i = 0; i < count; ++i) {
            if (pos + 4 > data.size()) return {};  // 0x839230 flags and delay
            const u16 flags = core::readU16(data.data() + pos);
            const u16 delay = core::readU16(data.data() + pos + 2);
            pos += 4;
            EventCueRef cue;
            cue.flags = flags;
            cue.frame = frame;
            cue.payload = pos;
            switch (type) {
                case 1: {  // 0x839340: word count includes its own first word
                    if (pos + 4 > data.size()) return {};
                    const u32 words = core::readU32(data.data() + pos);
                    if (words > 65536 || !skip(4u + size_t(words ? words - 1 : 0) * 4u)) return {};
                    break;
                }
                case 2:
                case 3:
                case 4: { // 0x83DAF0 / 0x83F3F0 / 0x840160: value and control points
                    if (flags & 0x20) {
                        if (pos + 8 > data.size()) return {};
                        const u32 pointType = core::readU32(data.data() + pos);
                        const u32 points = core::readU32(data.data() + pos + 4);
                        if (pointType > 4 || points > 4096) return {};
                        // 0x858B80: type, point count, Vec3 points, then one
                        // time key per three interior points (0x8588E0).
                        const u32 timeKeys = points < 3 ? 0 : (points - 2) / 3;
                        if (!skip(8u + size_t(points) * 12u + size_t(timeKeys) * 4u)) return {};
                    }
                    if (flags & 0x100) return {}; // 0xB61080 stock variant awaits its serializer
                    if (!skip(type == 2 ? 12 : type == 3 ? 16 : 36)) return {}; // 0x4EA410
                    break;
                }
                case 7:
                case 8:
                case 9: // 0x83C140: Vec3 plus two control Vec3s since v0x21
                    if (flags & 0x100) return {}; // 0xB61080 stock variant
                    if (!skip(36)) return {};
                    break;
                case 20: { // 0x843CA0: snapshot may carry an offset transform
                    if (pos + 12 > data.size()) return {};
                    const u32 snapshotFlags = core::readU32(data.data() + pos + 8);
                    if (!skip(12)) return {};
                    if ((snapshotFlags & 1) && !skip(0x90)) return {}; // 0x51A400
                    break;
                }
                case 10: // 0x839B80: resource and SLib type
                case 21: // 0x8414A0: OLI key and owner alias
                case 24: // 0x7965D0: Bink key and dummy
                    if (!skip(8)) return {};
                    break;
                case 11: // 0x83A100: comment, color, old parameter
                    if (!skip(136)) return {};
                    break;
                case 12: { // 0x845750 / 0x844160: camera type and interpolation
                    if (pos + 2 > data.size()) return {};
                    u16 cameraType = core::readU16(data.data() + pos);
                    pos += 2;
                    if (cameraType == 0xffff) {
                        if (pos + 6 > data.size()) return {};
                        cameraType = core::readU16(data.data() + pos + 4);
                        pos += 6;  // version and camType
                    }
                    if (!skip(1)) return {};  // camera flags
                    if (!(flags & 2)) {
                        if (cameraType == 1) {
                            // camera mark/version, inter flags, rotation, translation,
                            // focal value/type and focal interpolation parameters
                            if (!skip(4 + 4 + 1 + 48 + 12 + 4 + 4 + 8)) return {};
                            // Version >= 0x21 reads interpolation points and
                            // optional channel reference after the fixed block.
                            // 0x844160 -> 0x858B80 / 0x8588E0.
                            if (flags & 0x20) {
                                if (pos + 8 > data.size()) return {};
                                const u32 pointType = core::readU32(data.data() + pos);
                                const u32 points = core::readU32(data.data() + pos + 4);
                                if (pointType > 4 || points > 4096) return {};
                                const u32 timeKeys = points < 3 ? 0 : (points - 2) / 3;
                                if (!skip(8u + size_t(points) * 12u + size_t(timeKeys) * 4u)) return {};
                            }
                            if ((flags & 0x8000) && !skip(8)) return {};
                            if (flags & 0x100) return {}; // 0xB61080 stock variant
                        } else if (cameraType == 2) {
                            // 0x844A60 chooses an order from 0x7375F0. The
                            // order type 2's camera shake is 0x7A3210;
                            // order type 1's attached camera is 0x7A2440.
                            if (pos + 12 > data.size()) return {};
                            const u32 orderType = core::readU32(data.data() + pos + 8);
                            pos += 12;
                            if (pos + 4 > data.size()) return {};
                            const u32 orderVersion = core::readU32(data.data() + pos);
                            if (orderType == 2) {
                                if (!skip(orderVersion > 1 ? 48 : 44)) return {};
                            } else if (orderType == 1) {
                                if (pos + 16 > data.size()) return {};
                                const u32 orderFrame = core::readU32(data.data() + pos + 12);
                                pos += 16; // version, owner, channel, frame
                                if ((orderFrame != 0 || orderVersion < 2) && !skip(12)) return {};
                                if (pos + 5 > data.size()) return {};
                                pos += 1; // 0x7A2440's byte parameter
                                const u32 hasBlendCurve = core::readU32(data.data() + pos);
                                if (!skip(4) || hasBlendCurve) return {}; // 0xB61080
                                if (orderVersion > 2 && !skip(4)) return {};
                            } else return {};
                        } else if (cameraType != 0) return {};
                    }
                    break;
                }
                case 13: { // 0x83C970: animation action and playback speed
                    if (pos + 1 > data.size()) return {};
                    const u8 mark = data[pos++];
                    const u32 version = mark == 0xff && pos + 4 <= data.size()
                                            ? core::readU32(data.data() + pos) : 0;
                    if (mark == 0xff) pos += 4;
                    if (version > 4) return {};
                    if (version < 4 && mark == 0xff && !skip(1)) return {};
                    if (!skip(2)) return {}; // action
                    if (version > 1 && !skip(4)) return {}; // old flags
                    if (version > 2 && !skip(6)) return {}; // speed and start frame
                    if (version < 4) return {}; // older cue variants remain separate
                    break;
                }
                case 14: // 0x83F290: three typed float triples
                    if (!skip(48)) return {};
                    break;
                case 17: // 0x841DB0: spec flags, byte, blend, key, delay, start, frequency
                    if (!skip(17)) return {};
                    break;
                case 22: // 0x83B2C0: version followed by CHUK stock
                    if (!skip(4) || !chunk()) return {};
                    break;
                case 23: // 0x83AE20: nested event key, start frame and float in v0x24
                    if (!skip(12)) return {};
                    break;
                default: return {}; // an untraced serializer, never skip by scanning
            }
            cue.payloadSize = pos - cue.payload;
            track.cues.push_back(cue);
            frame += delay;
        }
        track.durationFrames = frame;
        track.metadata = pos;
        if (type == 21) {
            // 0x8415D0: metadata version/flags followed by its CHUK stock.
            // The 19 shipped Bink lists all use version 2 here.
            if (pos + 8 > data.size() || core::readU32(data.data() + pos) != 2) return {};
            pos += 8;
            if (!chunk()) return {};
        } else if (type == 24) {
            if (!skip(12)) return {};  // target texture, full-screen and display
        }
        track.metadataSize = pos - track.metadata;
        if (!skip(32)) return {};  // 0x790E40's editor fields
    }
    if (pos != data.size()) return {};
    return headers;
}

}  // namespace

std::optional<EventTimeline> parseEventTimeline(const res::Resource& resource) {
    const auto headers = trackHeaders(resource);
    if (headers.empty()) return std::nullopt;
    EventTimeline result;
    result.flags = core::readU32(resource.data().data() + 4);
    result.frameDelay = core::readF32(resource.data().data() + 8);
    result.tracks.reserve(headers.size());
    for (const TrackHeader& header : headers) result.tracks.push_back(header.track);
    return result;
}

std::optional<EventCameraValue> eventCameraValue(const res::Resource& list, const EventCueRef& cue) {
    const auto data = list.data();
    const size_t p = cue.payload;
    if (p > data.size() || cue.payloadSize > data.size() - p || cue.payloadSize < 9 ||
        core::readU16(data.data() + p) != 0xffff || core::readU32(data.data() + p + 2) != 1)
        return std::nullopt;
    // 0x845750: type zero has no order payload; the last key of each of the
    // nine shipped camera CINA tracks is this terminal cue.
    if (core::readU16(data.data() + p + 6) == 0) return std::nullopt;
    if (cue.payloadSize < 94 || core::readU16(data.data() + p + 6) != 1 ||
        core::readU32(data.data() + p + 9) != 0xffffffff ||
        core::readU32(data.data() + p + 13) != 2 || data[p + 17] != 0)
        return std::nullopt;
    EventCameraValue value;
    value.flags = data[p + 8];
    // 0x844160 reads each m_Rot*.m_type followed by its value and two
    // interpolation parameters. 0x6FE7E0 evaluates type 1 linearly, type
    // 2 as a hold and type 3 as a cubic (0x6FE890). The outgame menu's
    // fixed/transition camera orders use types 2 and 3 respectively.
    f32* angles[] = {&value.rotationDegrees.x, &value.rotationDegrees.y, &value.rotationDegrees.z};
    for (size_t axis = 0; axis < 3; ++axis) {
        const size_t at = p + 18 + axis * 16;
        value.rotationType[axis] = core::readU32(data.data() + at);
        if (value.rotationType[axis] < 1 || value.rotationType[axis] > 3) return std::nullopt;
        *angles[axis] = core::readF32(data.data() + at + 4);
        value.rotationParam0[axis] = core::readF32(data.data() + at + 8);
        value.rotationParam1[axis] = core::readF32(data.data() + at + 12);
    }
    value.position = {core::readF32(data.data() + p + 66), core::readF32(data.data() + p + 70),
                      core::readF32(data.data() + p + 74)};
    value.focal = core::readF32(data.data() + p + 78);
    value.focalType = core::readU32(data.data() + p + 82);
    if (value.focalType < 1 || value.focalType > 3) return std::nullopt;
    value.focalParam0 = core::readF32(data.data() + p + 86);
    value.focalParam1 = core::readF32(data.data() + p + 90);
    if (cue.flags & 0x20) {
        // 0x844160 -> 0x858B80: the interpolation point list follows the
        // fixed 94-byte order. CineEVT_CAM01-02 carries type 2 with two
        // Vec3 handles for 0x858630's cubic camera path.
        if (cue.payloadSize < 102) return std::nullopt;
        value.translationSplineType = core::readU32(data.data() + p + 94);
        const u32 count = core::readU32(data.data() + p + 98);
        if (count > 4096 || cue.payloadSize < 102 + size_t(count) * 12) return std::nullopt;
        value.translationControls.reserve(count);
        for (u32 i = 0; i < count; ++i) {
            const u8* q = data.data() + p + 102 + i * 12;
            value.translationControls.push_back({core::readF32(q), core::readF32(q+4), core::readF32(q+8)});
        }
    }
    return value;
}

zd_EventCueScale& zd_eventCueScale() {
    static zd_EventCueScale scale;  // DAT_00DAD3B8, DAT_00DAD3BC
    return scale;
}

std::optional<size_t> eventNextKey(const EventTrackRef& track, size_t cue) {
    // 0x83E2F0 (positions) and 0x83FF60 (quaternions)
    if (cue >= track.cues.size() || (track.cues[cue].flags & 0x12)) return std::nullopt;
    if (cue + 2 >= track.cues.size()) return 0;
    if (track.cues[cue + 1].flags & 2) return std::nullopt;
    return cue + 1;
}

std::optional<size_t> eventCameraNextKey(const EventTrackRef& track, size_t cue) {
    // 0x845900: index + 1 before the last active cue, else 0; held when this cue has 0x10 or
    // that one 2
    if (cue >= track.cues.size()) return std::nullopt;
    const size_t next = cue + 2 < track.cues.size() ? cue + 1 : 0;
    if ((track.cues[cue].flags & 0x10) || (track.cues[next].flags & 2)) return std::nullopt;
    return next;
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

std::vector<EventVideoTrack> parseEventVideoTracks(const res::Resource& resource, const big::Library& library) {
    std::vector<EventVideoTrack> found;
    const auto data = resource.data();
    const auto headers = trackHeaders(resource);
    if (headers.empty()) return found;
    const f32 frameDelay = core::readF32(data.data() + 8);

    // The video serializer is 0x796680; each cue is 0x7965D0. Verify the
    // resolved clip keys as well as the common header before accepting it.
    for (size_t index = 0; index < headers.size(); ++index) {
        const auto& [start, count, type, trackRef] = headers[index];
        (void)trackRef;
        if (type != 0x18 || count == 0) continue;
        const size_t events = start + 27;
        const size_t metadata = events + size_t(count) * 12;
        if (metadata + 12 > data.size()) continue;
        const u32 targetStored = core::readU32(data.data() + metadata);
        const u32 targetKey = resource.keyAt(metadata, targetStored);
        const u32 fullScreen = core::readU32(data.data() + metadata + 4);
        const u32 videoTarget = core::readU32(data.data() + metadata + 8);
        if (fullScreen > 1 || (targetKey && !hasExtension(library.nameOf(targetKey), ".tex"))) continue;

        EventVideoTrack track;
        track.trackIndex = u32(index);
        track.objectIndex = core::readU32(data.data() + start);
        track.flags = core::readU16(data.data() + start + 8);
        track.fullScreen = fullScreen != 0;
        track.targetKey = targetKey;
        track.videoTarget = videoTarget;
        track.frameDelay = frameDelay;
        u32 frame = 0;
        bool hasBink = false;
        bool valid = true;
        for (u16 i = 0; i < count; ++i) {
            const size_t event = events + size_t(i) * 12;
            const u32 stored = core::readU32(data.data() + event + 4);
            const u32 clipKey = resource.keyAt(event + 4, stored);
            if (clipKey && !hasExtension(library.nameOf(clipKey), ".bik")) { valid = false; break; }
            if (clipKey) hasBink = true;
            track.cues.push_back({clipKey, frame, core::readU16(data.data() + event)});
            frame += core::readU16(data.data() + event + 2);
        }
        if (!valid || !hasBink) continue;
        track.durationFrames = frame;
        found.push_back(std::move(track));
    }
    return found;
}

std::vector<EventSoundTrack> parseEventSoundTracks(const res::Resource& resource, const big::Library& library) {
    std::vector<EventSoundTrack> found;
    const auto data = resource.data();
    const auto headers = trackHeaders(resource);
    if (headers.empty()) return found;
    const f32 frameDelay = core::readF32(data.data() + 8);
    for (size_t index = 0; index < headers.size(); ++index) {
        const auto& [start, count, type, trackRef] = headers[index];
        (void)trackRef;
        if (type != 10 || count == 0) continue;
        const size_t events = start + 27;
        if (events + size_t(count) * 12 > data.size() ||
            (index + 1 < headers.size() && events + size_t(count) * 12 > headers[index + 1].start)) continue;
        EventSoundTrack track;
        track.trackIndex = u32(index);
        track.objectIndex = core::readU32(data.data() + start);
        track.flags = core::readU16(data.data() + start + 8);
        track.frameDelay = frameDelay;
        u32 frame = 0;
        bool valid = true;
        for (u16 i = 0; i < count; ++i) {
            const size_t event = events + size_t(i) * 12;
            const u32 stored = core::readU32(data.data() + event + 4);
            const u32 key = resource.keyAt(event + 4, stored);
            const u32 slibType = core::readU32(data.data() + event + 8);
            if (key && library.nameOf(key).empty()) { valid = false; break; }
            track.cues.push_back({key, frame, slibType ? slibType : 10,
                                  core::readU16(data.data() + event)});
            frame += core::readU16(data.data() + event + 2);
        }
        if (valid) { track.durationFrames = frame; found.push_back(std::move(track)); }
    }
    return found;
}

std::vector<EventScriptTrack> parseEventScriptTracks(const res::Resource& resource) {
    std::vector<EventScriptTrack> found;
    const auto data = resource.data();
    const auto headers = trackHeaders(resource);
    if (headers.empty()) return found;
    const f32 frameDelay = core::readF32(data.data() + 8);
    for (size_t index = 0; index < headers.size(); ++index) {
        const auto& [start, count, type, trackRef] = headers[index];
        (void)trackRef;
        if (type != 1) continue;
        const size_t end = index + 1 < headers.size() ? headers[index + 1].start : data.size();
        size_t cursor = start + 27;
        EventScriptTrack track;
        track.trackIndex = u32(index);
        track.objectIndex = core::readU32(data.data() + start);
        track.flags = core::readU16(data.data() + start + 8);
        track.frameDelay = frameDelay;
        u32 frame = 0;
        bool valid = true;
        for (u16 i = 0; i < count; ++i) {
            if (cursor + 8 > end) { valid = false; break; }
            const u16 flags = core::readU16(data.data() + cursor);
            const u16 delay = core::readU16(data.data() + cursor + 2);
            const u32 words = core::readU32(data.data() + cursor + 4);
            cursor += 8;
            // 0x839340 stores the count as the first word of a run-time array
            // and reads count-1 bytecode words. A zero count is an empty cue.
            const size_t serialized = words ? size_t(words - 1) * 4 : 0;
            if (words > 65536 || serialized > end - cursor) { valid = false; break; }
            EventScriptCue cue;
            cue.frame = frame;
            cue.flags = flags;
            cue.words.reserve(words ? words - 1 : 0);
            for (u32 j = 1; j < words; ++j) {
                cue.words.push_back(core::readU32(data.data() + cursor));
                cursor += 4;
            }
            track.cues.push_back(std::move(cue));
            frame += delay;
        }
        if (valid && cursor + 32 <= end) {
            track.durationFrames = frame;
            found.push_back(std::move(track));
        }
    }
    return found;
}

std::optional<EventSpin> parseEventSpin(const res::Resource& resource) {
    resource.expectTag("TRE_");
    const u32 version = resource.version();
    if (version >= 0x25) return std::nullopt;  // a later layout; 0x70C200 marks the list invalid
    res::Reader r(resource.data());
    const u32 trackCount = r.readU32();  // u32_NumTracks
    const u32 listFlags = r.readU32();   // m_Flags
    const f32 frameDelay = r.readF32();  // m_FrameDelay: seconds per event frame
    // One track only: the editor fields after a track's events aren't decoded, so a second
    // track can't be reached.
    if (trackCount != 1 || (listFlags & 2) || !(frameDelay > 0)) return std::nullopt;

    const u32 objectIndex = r.readU32();  // u32_ObjIdx: 0, the object that owns the list
    const u16 eventCount = r.readU16();   // u16_NumEvents
    const u8 type = r.readU8();           // u8_Type: 1, events that run AI scripts (0x791590)
    if (objectIndex != 0 || type != 1 || eventCount < 2) return std::nullopt;
    r.readU8();                              // u8_SpecFlags
    const u16 trackFlags = r.readU16();      // u16_Flags: 0x200 loops (0x791060)
    if (version == 0x1E) r.readU8(); else r.readU32();  // m_channel
    r.readU8();
    r.skip(12);                              // u32_Modifier, u32_Param1, u32_Param2
    if (!(trackFlags & 0x200)) return std::nullopt;  // plays once: not a spin

    // Events (0x839230, 0x839340): u16_Flags, a delay in frames, then the script's word count
    // and all but its first word. The last event only ends the track; the others run in turn.
    EventSpin spin;
    u32 frames = 0;
    for (u16 e = 0; e < eventCount; e++) {
        const u16 flags = r.readU16();
        const u16 delay = r.readU16();
        const u32 count = r.readU32();
        std::vector<u32> words(count > 0 ? count - 1 : 0);
        for (u32& w : words) w = r.readU32();
        if (e + 1 == eventCount) break;
        frames += delay;
        if (words.empty()) continue;
        // OBJ_RotateLocal(me, vector(x, y, z)): push the owner (0x190000), build a vector
        // (0x80C0000) from three float constants (0x150000 + value), call 0x1BBCFFFF.
        static constexpr std::array<u32, 11> kPattern = {0x00190000, 0, 0x080C0000, 0x00150000, 0, 0x00150000, 0,
                                                         0x00150000, 0, 0x1BBCFFFF, 0};
        if (words.size() != kPattern.size() || (flags & 6)) return std::nullopt;  // 2, 4: not run
        for (size_t i = 0; i < kPattern.size(); i++)
            if (i != 4 && i != 6 && i != 8 && words[i] != kPattern[i]) return std::nullopt;
        spin.step += core::Vec3{asFloat(words[4]), asFloat(words[6]), asFloat(words[8])};
    }
    spin.period = f32(frames) * frameDelay;
    if (!(spin.period > 0) || (spin.step.x == 0 && spin.step.y == 0 && spin.step.z == 0)) return std::nullopt;
    return spin;
}

}  // namespace k3d
