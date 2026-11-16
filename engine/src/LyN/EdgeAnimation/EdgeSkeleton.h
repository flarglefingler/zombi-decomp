#pragma once

#include <span>
#include <vector>

#include "Gear/Core/Types.h"
#include "EdgeAnimation/Quaternion.h"

// The Edge skeleton ('ES03', the PC copy kept in the .skn, skn+0x74; docs/formats/animation.md
// 1.6): the joints the animation job poses, their bind pose and their name hashes. The joint
// order is the .skn's bone order; the parents the job composes with are the bones' fathers
// (Skeleton/Skeleton.h), not this block's (joint, parent) pairs.
namespace LyN::EdgeAnimation {

// One joint's local transform as the runtime keeps it: 48 bytes, quaternion, translation (w 1),
// scale (w 1).
struct JointPose {
    Quat rotation;
    f32 translation[4] = {0, 0, 0, 1};
    f32 scale[4] = {1, 1, 1, 1};
};

class Skeleton {
public:
    // Reads an ES03 block. Throws core::LoadError.
    static Skeleton parse(std::span<const u8> blob);

    u32 numJoints() const { return u32(bind_.size()); }  // +0x10
    u32 numUserChannels() const { return numUserChannels_; }  // +0x12
    const std::vector<JointPose>& bindPose() const { return bind_; }  // rel +0x18
    const std::vector<u32>& hashes() const { return hashes_; }  // rel +0x20: the bones' m_channel

private:
    u32 numUserChannels_ = 0;
    std::vector<JointPose> bind_;
    std::vector<u32> hashes_;
};

}  // namespace LyN::EdgeAnimation
