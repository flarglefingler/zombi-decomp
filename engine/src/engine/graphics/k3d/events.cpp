#include "k3d/events.h"

#include <array>
#include <cctype>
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

struct TrackHeader { size_t start; u16 count; u8 type; };

std::vector<TrackHeader> trackHeaders(const res::Resource& resource) {
    resource.expectTag("TRE_");
    if (resource.version() >= 0x25) return {};  // 0x70C200
    const auto data = resource.data();
    if (data.size() < 12) return {};
    const u32 trackCount = core::readU32(data.data());
    if (!trackCount || trackCount > 1024 || !(core::readF32(data.data() + 8) > 0)) return {};

    // 0x70C200 reads each ordered track's object index, count and type before
    // 0x791590 dispatches it. All shipped lists referencing Bink have exactly
    // trackCount headers with the editor spec 0x7F and active flag 0x100.
    // [I, T111] These marker bytes locate variable-length track boundaries;
    // the individual serializers are being ported to replace the scan.
    std::vector<TrackHeader> headers;
    for (size_t start = 12; start + 27 <= data.size(); ++start) {
        const u16 count = core::readU16(data.data() + start + 4);
        const u8 type = data[start + 6];
        if (count > 256 || data[start + 7] != 0x7f ||
            !(core::readU16(data.data() + start + 8) & 0x100)) continue;
        switch (type) {  // constructors registered at 0x791590
            case 1: case 2: case 3: case 4: case 5: case 7: case 8: case 9:
            case 10: case 11: case 12: case 13: case 14: case 16: case 17:
            case 19: case 20: case 21: case 22: case 23: case 24:
                headers.push_back({start, count, type});
        }
    }
    if (headers.size() != trackCount) return {};
    return headers;
}

}  // namespace

std::vector<EventVideoTrack> parseEventVideoTracks(const res::Resource& resource, const big::Library& library) {
    std::vector<EventVideoTrack> found;
    const auto data = resource.data();
    const auto headers = trackHeaders(resource);
    if (headers.empty()) return found;
    const f32 frameDelay = core::readF32(data.data() + 8);

    // The video serializer is 0x796680; each cue is 0x7965D0. Verify the
    // resolved clip keys as well as the common header before accepting it.
    for (size_t index = 0; index < headers.size(); ++index) {
        const auto [start, count, type] = headers[index];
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
        const auto [start, count, type] = headers[index];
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
        const auto [start, count, type] = headers[index];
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
