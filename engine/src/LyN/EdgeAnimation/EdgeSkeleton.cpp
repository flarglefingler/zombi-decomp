#include "EdgeAnimation/EdgeSkeleton.h"

#include "Gear/Core/Bytes.h"
#include "Gear/Logging/Log.h"

namespace LyN::EdgeAnimation {

namespace {
constexpr u32 kTag = 0x45533033;  // 'ES03'

// A self-relative offset (0 = none)
size_t rel(std::span<const u8> b, size_t at) {
    const u32 v = Gear::readU32(b.data() + at);
    return v ? at + v : 0;
}
}  // namespace

Skeleton Skeleton::parse(std::span<const u8> b) {
    if (b.size() < 0x28 || Gear::readU32(b.data()) != kTag) throw Gear::LoadError("not an Edge skeleton (ES03)");
    Skeleton s;
    const u32 joints = Gear::readU16(b.data() + 0x10);
    s.numUserChannels_ = Gear::readU16(b.data() + 0x12);
    const size_t bind = rel(b, 0x18), hashes = rel(b, 0x20);
    if (!bind || !hashes || bind + 48 * size_t(joints) > b.size() || hashes + 4 * size_t(joints) > b.size())
        throw Gear::LoadError("ES03: bind pose or hashes out of the block");
    s.bind_.resize(joints);
    s.hashes_.resize(joints);
    for (u32 j = 0; j < joints; j++) {
        const u8* p = b.data() + bind + 48 * j;
        JointPose& jp = s.bind_[j];
        jp.rotation = {Gear::readF32(p), Gear::readF32(p + 4), Gear::readF32(p + 8), Gear::readF32(p + 12)};
        for (int i = 0; i < 4; i++) {
            jp.translation[i] = Gear::readF32(p + 16 + 4 * i);
            jp.scale[i] = Gear::readF32(p + 32 + 4 * i);
        }

        s.hashes_[j] = Gear::readU32(b.data() + hashes + 4 * j);
    }

    return s;
}

}  // namespace LyN::EdgeAnimation
