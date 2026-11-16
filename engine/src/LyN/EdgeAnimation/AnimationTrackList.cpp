#include "EdgeAnimation/track_list.h"

#include "Gear/Logging/Log.h"

namespace LyN::EdgeAnimation {

AnimationTrackList AnimationTrackList::load(const LyN::Resource::Resource& resource) {
    resource.expectTag("TRL_");
    const u32 version = resource.version();
    if (version < 0x21) throw Gear::LoadError(Gear::format("track list version %u (event tracks) isn't read", version));
    LyN::Resource::Reader r(resource.data());
    AnimationTrackList t;
    t.flags_ = r.readU32();
    t.frameDelay_ = r.readF32();

    if (t.flags_ & 2) {
        // The signals (0x797730): u16 dummy_default (0xC0DE: a u32 version follows), u32 the list
        // count, then per list (0x7977E0) u32 m_id, u32 len and len signals (0x835A80): f32 m_time,
        // f32 m_length, u32 m_flags, u32 type, then type 0 u32 m_id (0x84BD70), else a sound
        // (0x84BDE0): u32 m_mdfRank, [u32 m_soundBank (version > 0x21)], u32 m_soundId, u32 m_channel
        if (r.readU16() == 0xC0DE) r.skip(4);
        const u32 lists = r.readU32();
        t.signalLists_.resize(lists);
        for (SignalList& list : t.signalLists_) {
            list.id = r.readU32();
            list.signals.resize(r.readU32());
            for (Signal& s : list.signals) {
                s.time = r.readF32();
                s.length = r.readF32();
                s.flags = r.readU32();
                s.type = r.readU32();
                s.id = r.readU32();
                if (s.type != 0) {
                    if (version > 0x21) s.soundBank = r.readU32();
                    s.soundId = r.readU32();
                    s.channel = r.readU32();
                }
            }
        }
    }

    const u32 size = r.readU32();
    const u8* blob = r.take(size);
    if (size) {
        t.animation_ = LyN::EdgeAnimation::Animation::parse(std::vector<u8>(blob, blob + size));
        t.hasAnimation_ = true;
    }

    r.skip(4);  // isEdgeAnimOrig
    if (version >= 0x20) t.speed_ = r.readF32();
    if (r.remaining()) throw Gear::LoadError(Gear::format("track list: %zu bytes left over", r.remaining()));
    return t;
}

}  // namespace LyN::EdgeAnimation
