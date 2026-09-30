#include "anim/track_list.h"

#include "core/log.h"

namespace anim {

TrackList TrackList::load(const res::Resource& resource) {
    resource.expectTag("TRL_");
    const u32 version = resource.version();
    if (version < 0x21) throw core::LoadError(core::format("track list version %u (event tracks) isn't read", version));
    res::Reader r(resource.data());
    TrackList t;
    t.flags_ = r.readU32();
    t.frameDelay_ = r.readF32();
    if (t.flags_ & 2) {
        // The signals (0x797730): u16 dummy_default (0xC0DE: a u32 version follows), u32 size, then
        // per list (0x7977E0) u32 m_id, u32 len and len signals (0x835A80): f32 m_time, f32
        // m_length, u32 m_flags, u32 type, then type 0 u32 m_id, else a sound: u32 m_mdfRank,
        // [u32 m_soundBank (version > 0x21)], u32 m_soundId, u32 m_channel
        if (r.readU16() == 0xC0DE) r.skip(4);
        const u32 lists = r.readU32();
        for (u32 i = 0; i < lists; i++) {
            r.skip(4);
            const u32 len = r.readU32();
            for (u32 s = 0; s < len; s++) {
                r.skip(12);
                const u32 type = r.readU32();
                r.skip(type == 0 ? 4 : (version > 0x21 ? 16 : 12));
            }
        }
    }
    const u32 size = r.readU32();
    const u8* blob = r.take(size);
    if (size) {
        t.animation_ = edge::Animation::parse(std::vector<u8>(blob, blob + size));
        t.hasAnimation_ = true;
    }
    r.skip(4);  // isEdgeAnimOrig
    if (version >= 0x20) t.speed_ = r.readF32();
    if (r.remaining()) throw core::LoadError(core::format("track list: %zu bytes left over", r.remaining()));
    return t;
}

}  // namespace anim
