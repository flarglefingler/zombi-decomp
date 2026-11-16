#pragma once

#include <span>
#include <vector>

#include "Gear/Core/Types.h"
#include "EdgeAnimation/EdgeSkeleton.h"

// An Edge animation ('EA05', the blob a track list carries; docs/formats/animation.md 1.5 and
// 2.1): constant channels, and frame sets of key-reduced samples at 30 Hz interpolated linearly
// between the kept keys (Edge's slerp for rotations). Channels name joints by hash; a leaf is
// evaluated onto a skeleton's bind pose.
namespace LyN::EdgeAnimation {

class Animation {
public:
    // Reads the header of an EA05 blob, which it keeps (the frame sets are read from it at each
    // evaluation). Throws core::LoadError, also for bit-packed channels (header +0x26, 0 in every
    // shipped animation), which aren't implemented.
    static Animation parse(std::vector<u8> blob);

    f32 duration() const { return duration_; }    // +0x04
    f32 frequency() const { return frequency_; }  // +0x08: 29.999994 in every file
    u16 headerSize() const { return headerSize_; }  // +0x0C, which the leaf copies (0x781D20)

    // Per-joint weight bytes (+0x28 size, at the offset +0x34 holds from the animation's start; the
    // pointer at +0x2C is a run-time field, 0 in the files): `MC1_FGH_W01_STD_Select_In` and
    // `MC1_FGH_W02_STD_Select_In`, the first-person take-in animations, have them. The job copies
    // them raw into the leaf's pose (0xC34750), per joint of the skeleton; the blend (0xC35410) and
    // the joint matrices (0xC2E3A0) go by them (EdgeAnimation/Blend.h).
    bool hasJointWeights() const { return weightsSize_ != 0; }
    std::span<const u8> jointWeights() const { return {blob_.data() + weightsAt_, weightsSize_}; }

    // One leaf at `time` (s), 0xC34750's evaluate command: `pose` (the skeleton's joints plus one
    // spare slot, where channels without a joint go) becomes the skeleton's bind pose (0xC34460)
    // with the animation's channels written over it (0xAA3E90). User channels aren't evaluated
    // (no skeleton the engine animates has any).
    void evaluate(f32 time, const Skeleton& skeleton, std::vector<JointPose>& pose) const;

    // One joint at `time` (0xAA45B0, the runtime's single-joint evaluate, which the anim player's
    // magic-box sample and ACT_MBFinalPosGet use): the joint's bind pose with the channels whose list
    // entry equals `index` written over it. The entries are indices into the animation's hash table,
    // compared with the skeleton's joint index directly: MagicBox is entry 0 of every animation and
    // joint 0 of the skeletons (docs/formats/animation.md 3.7).
    JointPose evaluateJoint(f32 time, const Skeleton& skeleton, u32 index) const;

private:
    // Where a time falls in the frame sets (0xC34750 stages 1 and 3) and the set's blocks (0xAA3E90)
    struct Frame {
        u32 n = 0;       // the set's intermediate frames
        u32 idx = 0;     // the frame in the set, truncated
        f32 frac = 0;
        size_t bits = 0;                              // the key bits
        size_t first[3] = {}, keys[3] = {}, last[3] = {};  // rotations, translations, scales
    };

    bool frameLocate(f32 time, Frame& f) const;
    u32 keyBit(const Frame& f, u32 channel, u32 p) const;
    u32 keyCount(const Frame& f, u32 channel) const;

    // Animated channel `channel` (the c-th of its kind) interpolated at the frame into jp
    void keyInterpolate(const Frame& f, int kind, u32 c, u32 channel, u32 run, JointPose& jp) const;

    // 0xC376C0 -> 0xC37620: each channel of a list (its padded count) to a skeleton joint by
    // hash, numJoints when there's none.
    void remap(const Skeleton& skeleton, std::vector<u16> joints[8]) const;
    u32 animHash(u16 index) const;

    std::vector<u8> blob_;
    f32 duration_ = 0, frequency_ = 0;
    u16 headerSize_ = 0;
    u16 numHashes_ = 0;       // +0x0E
    u16 numFrameSets_ = 0;    // +0x12, the last only ends the one before
    u16 counts_[8]{};         // +0x16: constant R, T, S, user; animated R, T, S, user
    u32 weightsSize_ = 0;     // +0x28
    size_t weightsAt_ = 0;    // +0x34: the weight bytes' offset from the animation's start
    size_t hashes_ = 0;       // rel +0x60
    size_t lists_[8]{};       // +0x70: each list's offset (constant R padded to 8 entries, the rest to 4)
    size_t constR_ = 0, constT_ = 0, constS_ = 0;  // rel +0x40, +0x44, +0x48
    size_t setOffsets_ = 0, setTable_ = 0;         // rel +0x38, +0x3C
};

}  // namespace LyN::EdgeAnimation
