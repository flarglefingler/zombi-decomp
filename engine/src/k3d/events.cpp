#include "k3d/events.h"

#include <array>
#include <cstring>
#include <vector>

namespace k3d {

namespace {

f32 asFloat(u32 v) {
    f32 f;
    std::memcpy(&f, &v, 4);
    return f;
}

}  // namespace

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
