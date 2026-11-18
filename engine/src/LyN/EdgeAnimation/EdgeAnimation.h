#pragma once

#include <span>
#include <vector>
#include <cmath>

#include "Gear/Types.h"

// The Edge animation runtime the exe carries (Sony's Edge Animation), as three parts in this order:
//   Quat                  Edge's quaternions: the 48-bit "smallest three" key decoding and the approximated slerp
//   JointPose, Skeleton   the Edge skeleton ('ES03', kept in the .skn): one joint's local transform, the bind pose
//   Animation             an Edge animation ('EA05', the blob a .trl carries): reads it and evaluates it at a time
// Was: EdgeAnimation.h (Animation), EdgeSkeleton.h (JointPose, Skeleton), Quaternion.h (Quat).
// Specified by docs/formats/animation.md 1.5, 1.6, 2.1 and 3.7; the animation job that runs it is in
// EdgeAnimation/AnimationTrackList.h.

namespace LyN::EdgeAnimation {

// Edge's quaternions (Sony's Edge Animation runtime, which the exe carries;
// docs/formats/animation.md 1.5 and 2.1): the 48-bit "smallest three" keys, and the approximated
// slerp that the key interpolation (0xAA9B70) and the pose blend (0xC35410) share. Both run four
// channels at a time in SSE single precision; the functions here do one, with the same operations
// in the same order (the file is built with -ffp-contract=off).
struct Quat {
    f32 x = 0, y = 0, z = 0, w = 1;
};

// The SSE estimates the runtime takes: rsqrtps (the slerp's √(1 − d), the joint matrices'
// normalisation, 0xC2E3A0) and rcpps (the slerp's 1 / sin θ, the per-joint weight rescale of
// 0xC35410). They are 12-bit approximations whose last bits differ between CPUs, so no result can
// be matched bit for bit; here they are the exact values (docs/deviations.md #8). This is the
// only place they are defined.
inline f32 rsqrtEstimate(f32 x) { return 1.0f / std::sqrt(x); }
inline f32 rcpEstimate(f32 x) { return 1.0f / x; }

// The 48-bit key decoding's scale and bias: each 15-bit component times √2 / 32767, minus 1/√2
constexpr f32 kQuatKeyStep = 4.315969e-05f;
constexpr f32 kQuatKeyBias = -0.70710677f;

// The slerp's dot product above which it takes linear weights (0xAA9B70, 0xC35410; the job's
// towards-the-bind-pose slerp of 0xC2E3A0 uses the same value)
constexpr f32 kSlerpLinearDot = 0.999f;

// 0xAAB620 (constant rotations) and 0xAA9B70 (keys): three big-endian u16 words w0 w1 w2 hold
// three components of 15 bits each, a = w0, b = w1 >> 1, c = ((w1 & 1) << 16 | w2) >> 2, each
// times 4.315969e-05 (√2 / 32767) minus 1/√2; the fourth, the largest, is √(((1 − a²) − b²) − c²)
// (sqrtps, exact) and goes in at index w2 & 3 of (x, y, z, w).
inline Quat decode48(const u8* bytes) {
    const u32 word0 = u32(bytes[0]) << 8 | bytes[1];
    const u32 word1 = u32(bytes[2]) << 8 | bytes[3];
    const u32 word2 = u32(bytes[4]) << 8 | bytes[5];
    const u32 packed = word1 << 16 | word2;

    const f32 a = f32(i32(word0)) * kQuatKeyStep + kQuatKeyBias;
    const f32 b = f32(i32(packed >> 17)) * kQuatKeyStep + kQuatKeyBias;
    const f32 c = f32(i32((packed << 15) >> 17)) * kQuatKeyStep + kQuatKeyBias;
    const f32 largest = std::sqrt(((1.0f - a * a) - b * b) - c * c);

    f32 components[4];
    const u32 largestIndex = word2 & 3;  // the low two bits of the third word
    const f32 rest[3] = {a, b, c};

    for (u32 i = 0, restIndex = 0; i < 4; i++) components[i] = i == largestIndex ? largest : rest[restIndex++];
    return {components[0], components[1], components[2], components[3]};
}

// Edge's slerp from q0 (weight 1 − u) to q1 (weight u): the shortest way (q0 takes the dot's
// sign), linear weights above d = 0.999, otherwise the angle from a four-term polynomial acos
// (Abramowitz–Stegun 4.4.46's first terms, the last in d⁴) times √(1 − d) as r − r·d with
// r = rsqrt(1 − d), and the sines from a fifth-order polynomial; not normalised.
//   0xAA9B70 (keys, 0xAAB2E4..): q0 the key before, q1 the key after;
//   0xC35410 (poses, 0xC35CF9..): q0 the left pose, q1 the right.
// Dot product ((y0·y1 + x0·x1) + z0·z1) + w0·w1; result q1·w1 + q0·(w0·s).
inline Quat slerp(const Quat& q0, const Quat& q1, f32 u) {
    const f32 dot = ((q1.y * q0.y + q1.x * q0.x) + q1.z * q0.z) + q1.w * q0.w;
    const f32 sign = dot < 0.0f ? -1.0f : 1.0f;
    const f32 d = sign * dot;
    f32 weight0, weight1;

    if (kSlerpLinearDot < d) {
        weight0 = 1.0f - u;
        weight1 = u;
    } else {
        const f32 angleBase = 1.5707963f - (0.2145988f - (0.08897899f - d * 0.050174303f * d) * d) * d;
        const f32 r = rsqrtEstimate(1.0f - d);
        const f32 theta = angleBase * (r - r * d);

        auto sine = [](f32 angle) {
            const f32 angle2 = angle * angle;
            return ((((angle2 * 2.7526e-06f + -0.000198409f) * angle2 + 0.008333332f) * angle2 + -0.16666667f) *
                        angle2 +
                    1.0f) *
                   angle;
        };

        const f32 sinTheta = sine(theta);
        const f32 k0 = rcpEstimate(sinTheta);
        const f32 k = (1.0f - k0 * sinTheta) * k0 + k0;  // one Newton step

        weight0 = sine(theta * (1.0f - u)) * k;
        weight1 = sine(theta * u) * k;
    }

    weight0 = weight0 * sign;
    return {q1.x * weight1 + q0.x * weight0, q1.y * weight1 + q0.y * weight0, q1.z * weight1 + q0.z * weight0,
            q1.w * weight1 + q0.w * weight0};
}

// The Edge skeleton ('ES03', the PC copy kept in the .skn, skn+0x74; docs/formats/animation.md
// 1.6): the joints the animation job poses, their bind pose and their name hashes. The joint
// order is the .skn's bone order; the parents the job composes with are the bones' fathers
// (Skeleton/Skeleton.h), not this block's (joint, parent) pairs.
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

// An Edge animation ('EA05', the blob a track list carries; docs/formats/animation.md 1.5 and
// 2.1): constant channels, and frame sets of key-reduced samples at 30 Hz interpolated linearly
// between the kept keys (Edge's slerp for rotations). Channels name joints by hash; a leaf is
// evaluated onto a skeleton's bind pose.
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
    // the joint matrices (0xC2E3A0) go by them (EdgeAnimation/AnimationTrackList.h).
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
    static constexpr int kListCount = 8;  // the channel lists: constant R, T, S, user; animated R, T, S, user

    // Where a time falls in the frame sets (0xC34750 stages 1 and 3) and the set's blocks (0xAA3E90)
    struct Frame {
        u32 numFrames = 0;     // the set's intermediate frames
        u32 index = 0;         // the frame in the set, truncated
        f32 fraction = 0;      // what is left of the frame after the truncation
        size_t keyBitsAt = 0;  // the key bits
        size_t first[3] = {};  // the first keys: rotations, translations, scales
        size_t keys[3] = {};   // the keys between: rotations, translations, scales
        size_t last[3] = {};   // the last keys: rotations, translations, scales
    };

    bool frameLocate(f32 time, Frame& frame) const;
    u32 keyBit(const Frame& frame, u32 channel, u32 bitIndex) const;
    u32 keyCount(const Frame& frame, u32 channel) const;

    // Animated channel `channel` (the indexInKind-th of its kind) interpolated at the frame into joint
    void keyInterpolate(const Frame& frame, int kind, u32 indexInKind, u32 channel, u32 run, JointPose& joint) const;

    // 0xC376C0 -> 0xC37620: each channel of a list (its padded count) to a skeleton joint by
    // hash, numJoints when there's none.
    void remap(const Skeleton& skeleton, std::vector<u16> joints[kListCount]) const;
    u32 animHash(u16 index) const;

    std::vector<u8> blob_;
    f32 duration_ = 0, frequency_ = 0;
    u16 headerSize_ = 0;
    u16 numHashes_ = 0;       // +0x0E
    u16 numFrameSets_ = 0;    // +0x12, the last only ends the one before
    u16 counts_[kListCount]{};         // +0x16: constant R, T, S, user; animated R, T, S, user
    u32 weightsSize_ = 0;     // +0x28
    size_t weightsAt_ = 0;    // +0x34: the weight bytes' offset from the animation's start
    size_t hashes_ = 0;       // rel +0x60
    size_t lists_[kListCount]{};       // +0x70: each list's offset (constant R padded to 8 entries, the rest to 4)
    size_t constR_ = 0, constT_ = 0, constS_ = 0;  // rel +0x40, +0x44, +0x48
    size_t setOffsets_ = 0, setTable_ = 0;         // rel +0x38, +0x3C
};

}  // namespace LyN::EdgeAnimation
