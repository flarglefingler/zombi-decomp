#include "EdgeAnimation/EdgeAnimation.h"

#include <cmath>

#include "Gear/Types.h"
#include "Gear/Logging/Log.h"

// The Edge animation reader and evaluator, and the Edge skeleton reader (the runtime's quaternion helpers are inline in
// the header). Two parts in this order:
//   Animation         reads an 'EA05' blob (parse) and evaluates it at a time, a whole pose (evaluate, 0xC34750) or
//                     one joint (evaluateJoint, 0xAA45B0), through the frame set lookup and the key interpolation
//   Skeleton::parse   reads an 'ES03' block: the joints' bind pose and name hashes (kept after the animation: with
//                     it first the compiler outlines the shared code differently, so the object code would change)
// Was: EdgeAnimation.cpp (Animation), EdgeSkeleton.cpp (Skeleton).
// Specified by docs/formats/animation.md 1.5, 1.6, 2.1 and 3.7. Built with -ffp-contract=off (the slerp and the
// key interpolation keep the runtime's exact float operations).

namespace LyN::EdgeAnimation {

namespace {

constexpr u32 kTag = 0x45413035;  // 'EA05', checked at 0xC348CA

// The EA05 header: its smallest size and where each field is (offsets from the animation's start; the "rel" ones are
// self-relative, read through rel())
constexpr int kMinSize = 0x70;              // the header and nothing after it
constexpr int kDurationAt = 0x04;           // f32
constexpr int kFrequencyAt = 0x08;          // f32
constexpr int kHeaderSizeAt = 0x0C;         // u16
constexpr int kHashCountAt = 0x0E;          // u16
constexpr int kFrameSetCountAt = 0x12;       // u16
constexpr int kCountsAt = 0x16;             // 8 u16: the channel counts of the lists
constexpr int kBitPackedFlagsAt = 0x26;     // u8, 0 in every shipped animation
constexpr int kWeightsSizeAt = 0x28;        // u32
constexpr int kWeightsAtField = 0x34;       // u32 the weight bytes' offset
constexpr int kSetOffsetsAt = 0x38;         // rel: the frame sets' offsets
constexpr int kSetTableAt = 0x3C;           // rel: the frame sets' first frame and intermediate frame count
constexpr int kConstRotationsAt = 0x40;     // rel
constexpr int kConstTranslationsAt = 0x44;  // rel
constexpr int kConstScalesAt = 0x48;        // rel
constexpr int kHashesAtField = 0x60;        // rel: the hash table
constexpr int kListsAt = 0x70;              // the 8 channel lists follow the header

// The channel lists: 0..3 constant (rotations, translations, scales, user), 4..7 animated (the same kinds)
constexpr int kConstRotationList = 0;
constexpr int kFirstAnimatedList = 4;
constexpr size_t kConstRotationListPadding = 8;  // the constant rotation list is padded to 8 entries
constexpr size_t kListPadding = 4;               // the others to 4
constexpr int kListEntryBytes = 2;               // one u16 per channel

// The channel kinds an animation interpolates (and the index of Frame's arrays)
constexpr int kRotationKind = 0;
constexpr int kTranslationKind = 1;
constexpr int kKindCount = 3;  // rotations, translations, scales

// The channel data
constexpr int kRotationKeyBytes = 6;     // a 48-bit key
constexpr int kVectorKeyBytes = 12;      // three floats (translations and scales)
constexpr int kTableEntryBytes = 4;      // an entry of the hash table, and of the frame set table
constexpr int kSetOffsetEntryBytes = 8;  // an entry of the frame sets' offsets
constexpr int kSetOffsetFieldAt = 4;     // the set's offset inside that entry

// A frame set (0xAA3E90): 16 header bytes, then the 8 block sizes; the blocks of the following set end this one
constexpr int kBlockHeaderBytes = 16;
constexpr int kBlockSizeCount = 8;              // first R, T, S, user; keys R, T, S, user
constexpr size_t kKeysAlignment = 4;           // the keys end, rounded up to 4 bytes
constexpr size_t kNextAlignment = 16;          // the next set, rounded up to 16 bytes
constexpr int kWarningFrameSetOutside = 9001;  // the log code of a frame set that reaches out of the animation

size_t rel(const std::vector<u8>& bytes, size_t at) {
    const u32 offset = Gear::readU32(bytes.data() + at);
    return offset ? at + offset : 0;
}

size_t padded(size_t count, size_t multiple) { return (count + multiple - 1) & ~(multiple - 1); }

}  // namespace

Animation Animation::parse(std::vector<u8> blob) {
    if (blob.size() < kMinSize || Gear::readU32(blob.data()) != kTag)
        throw Gear::LoadError("edgeAnim: unexpected animation tag");

    Animation animation;
    const u8* bytes = blob.data();
    animation.duration_ = Gear::readF32(bytes + kDurationAt);
    animation.frequency_ = Gear::readF32(bytes + kFrequencyAt);
    animation.headerSize_ = Gear::readU16(bytes + kHeaderSizeAt);
    animation.numHashes_ = Gear::readU16(bytes + kHashCountAt);
    animation.numFrameSets_ = Gear::readU16(bytes + kFrameSetCountAt);
    for (int i = 0; i < kListCount; i++) animation.counts_[i] = Gear::readU16(bytes + kCountsAt + 2 * i);

    if (bytes[kBitPackedFlagsAt]) {
        throw Gear::LoadError(
            Gear::format("edgeAnim: bit-packed channels (flags %02X) aren't implemented", bytes[kBitPackedFlagsAt]));
    }

    animation.weightsSize_ = Gear::readU32(bytes + kWeightsSizeAt);
    animation.weightsAt_ = Gear::readU32(bytes + kWeightsAtField);
    if (animation.weightsSize_ && size_t(animation.weightsAt_) + animation.weightsSize_ > blob.size())
        throw Gear::LoadError("edgeAnim: the joint weights are out of the animation");

    animation.hashes_ = rel(blob, kHashesAtField);
    size_t listEnd = kListsAt;
    for (int i = 0; i < kListCount; i++) {
        animation.lists_[i] = listEnd;
        listEnd += padded(animation.counts_[i], i == kConstRotationList ? kConstRotationListPadding : kListPadding) *
                   kListEntryBytes;
    }

    animation.constR_ = rel(blob, kConstRotationsAt);
    animation.constT_ = rel(blob, kConstTranslationsAt);
    animation.constS_ = rel(blob, kConstScalesAt);
    animation.setOffsets_ = rel(blob, kSetOffsetsAt);
    animation.setTable_ = rel(blob, kSetTableAt);

    const size_t size = blob.size();
    auto within = [&](size_t offset, size_t length) { return offset && offset + length <= size; };
    if (listEnd > size || !within(animation.hashes_, kTableEntryBytes * size_t(animation.numHashes_)) ||
        (animation.counts_[0] && !within(animation.constR_, kRotationKeyBytes * size_t(animation.counts_[0]))) ||
        (animation.counts_[1] && !within(animation.constT_, kVectorKeyBytes * size_t(animation.counts_[1]))) ||
        (animation.counts_[2] && !within(animation.constS_, kVectorKeyBytes * size_t(animation.counts_[2]))) ||
        (animation.numFrameSets_ &&
         (!within(animation.setOffsets_, kSetOffsetEntryBytes * size_t(animation.numFrameSets_)) ||
          !within(animation.setTable_, kTableEntryBytes * size_t(animation.numFrameSets_)))))
        throw Gear::LoadError("edgeAnim: a block is out of the animation");

    animation.blob_ = std::move(blob);

    return animation;
}

u32 Animation::animHash(u16 index) const {
    // The channel lists' padding entries index one past the table (numHashes): the exe reads the
    // word that follows it (0 in the shipped files, so they match no joint)
    const size_t at = hashes_ + kTableEntryBytes * size_t(index);
    return at + kTableEntryBytes <= blob_.size() ? Gear::readU32(blob_.data() + at) : 0;
}

void Animation::remap(const Skeleton& skeleton, std::vector<u16> joints[kListCount]) const {
    // 0xC376C0: the rotation, translation and scale lists, constant then animated (the user lists
    // aren't mapped). 0xC37620: the search for a channel's hash resumes where the last one was
    // found and restarts at 0 after a miss; a miss is the spare slot numJoints.
    const std::vector<u32>& skeletonHashes = skeleton.hashes();
    const u32 numJoints = skeleton.numJoints();
    for (int list : {0, 1, 2, 4, 5, 6}) {
        const size_t count =
            padded(counts_[list], list == kConstRotationList ? kConstRotationListPadding : kListPadding);
        joints[list].resize(count);

        u32 search = 0;
        for (size_t c = 0; c < count; c++) {
            const u32 hash = animHash(Gear::readU16(blob_.data() + lists_[list] + kListEntryBytes * c));
            while (search < numJoints && skeletonHashes[search] != hash) search++;
            if (search == numJoints) {
                joints[list][c] = u16(numJoints);
                search = 0;
            } else {
                joints[list][c] = u16(search);
            }
        }
    }
}

bool Animation::frameLocate(f32 time, Frame& frame) const {
    // 0xC34750, stage 1: the frame (SSE, clamped at 0) and its frame set, by binary search over the
    // sets' first frames (the last entry is never chosen)
    const u8* bytes = blob_.data();
    f32 frameNumber = time * frequency_;
    if (0.0f > frameNumber) frameNumber = 0.0f;

    const u16 whole = u16(i32(frameNumber));  // cvttss2si, then the low word
    u32 lo = 0, hi = u32(numFrameSets_) - 1;
    if (1 < hi) {
        do {
            const u32 mid = (lo + hi) >> 1;
            if (Gear::readU16(bytes + setTable_ + kTableEntryBytes * mid) <= whole)
                lo = mid;
            else
                hi = mid;
        } while (lo + 1 < hi);
    }

    const u32 firstFrame = Gear::readU16(bytes + setTable_ + kTableEntryBytes * lo);
    frame.numFrames = Gear::readU16(bytes + setTable_ + kTableEntryBytes * lo + 2);

    // Stage 3 (x87): the frame in the set, truncated, and the fraction, exact before its rounding
    // to f32; past the set's last intermediate frame, the last frame
    const f64 inSet = f64(frameNumber) - f64(firstFrame);
    frame.index = u32(i64(inSet));
    frame.fraction = f32(inSet - f64(frame.index));
    if (frame.index > frame.numFrames) {
        frame.index = frame.numFrames;
        frame.fraction = 1.0f;
    }

    // 0xAA3E90: the frame set's blocks (offsets from the animation's start, which is 16-aligned)
    const size_t set = Gear::readU32(bytes + setOffsets_ + kSetOffsetEntryBytes * lo + kSetOffsetFieldAt);
    u16 blockSize[kBlockSizeCount];
    for (int i = 0; i < kBlockSizeCount; i++) blockSize[i] = Gear::readU16(bytes + set + 2 * i);

    frame.first[0] = set + kBlockHeaderBytes;
    frame.first[1] = frame.first[0] + blockSize[0];
    frame.first[2] = frame.first[1] + blockSize[1];
    const size_t firstUser = frame.first[2] + blockSize[2];
    frame.keyBitsAt = firstUser + blockSize[3];

    const u32 numAnimated = u32(counts_[4]) + counts_[5] + counts_[6] + counts_[7];
    frame.keys[0] = frame.keyBitsAt + ((numAnimated * frame.numFrames + 7) >> 3);  // the key bits, rounded up to bytes
    frame.keys[1] = frame.keys[0] + blockSize[4];
    frame.keys[2] = frame.keys[1] + blockSize[5];

    const size_t keysUser = (frame.keys[2] + blockSize[6] + (kKeysAlignment - 1)) & ~(kKeysAlignment - 1);
    const size_t next = (keysUser + blockSize[7] + (kNextAlignment - 1)) & ~(kNextAlignment - 1);
    u16 lastSize[kKindCount];

    for (int i = 0; i < kKindCount; i++) lastSize[i] = Gear::readU16(bytes + next + 2 * i);
    frame.last[0] = next + kBlockHeaderBytes;
    frame.last[1] = frame.last[0] + lastSize[0];
    frame.last[2] = frame.last[1] + lastSize[1];
    if (frame.last[2] + lastSize[2] > blob_.size()) {
        Gear::logCoded("Edge", Gear::Severity::Warning, kWarningFrameSetOutside, "frame set %u is out of the animation",
                       lo);
        return false;
    }

    return true;
}

u32 Animation::keyBit(const Frame& frame, u32 channel, u32 bitIndex) const {
    // A channel's n key bits, big-endian, most significant first; bit p set: frame p + 1 of the set
    // has a key
    const u32 at = channel * frame.numFrames + bitIndex;
    return (blob_[frame.keyBitsAt + (at >> 3)] >> (7 - (at & 7))) & 1u;  // byte at / 8, bit at % 8 from the top
}

u32 Animation::keyCount(const Frame& frame, u32 channel) const {
    u32 total = 0;
    for (u32 p = 0; p < frame.numFrames; p++) total += keyBit(frame, channel, p);
    return total;
}

void Animation::keyInterpolate(const Frame& frame, int kind, u32 indexInKind, u32 channel, u32 run,
                               JointPose& joint) const {
    // One animated channel (0xAA9B70 rotations, 0xAA8700 translations and scales): its key bits
    // bracket the frame; its keys follow the `run` keys of the channels of its kind before it
    const u8* bytes = blob_.data();
    const size_t stride = kind == kRotationKind ? kRotationKeyBytes : kVectorKeyBytes;
    u32 total = 0, before = 0;

    for (u32 p = 0; p < frame.numFrames; p++) {
        const u32 bit = keyBit(frame, channel, p);
        total += bit;
        if (p < frame.index) before += bit;
    }

    u32 keyFrameBefore = 0, keyFrameAfter = frame.numFrames + 1;
    for (u32 p = frame.index; p-- > 0;)
        if (keyBit(frame, channel, p)) {
            keyFrameBefore = p + 1;
            break;
        }
    for (u32 p = frame.index; p < frame.numFrames; p++)
        if (keyBit(frame, channel, p)) {
            keyFrameAfter = p + 1;
            break;
        }

    const size_t keyBeforeAt =
        before == 0 ? frame.first[kind] + stride * indexInKind : frame.keys[kind] + stride * (run + before - 1);
    const size_t keyAfterAt =
        before == total ? frame.last[kind] + stride * indexInKind : frame.keys[kind] + stride * (run + before);
    const f32 fromKey = f32(i32(frame.index - keyFrameBefore)), toKey = f32(i32(keyFrameAfter - frame.index));
    const f32 u = (fromKey + frame.fraction) / (toKey + fromKey);

    if (kind == kRotationKind) {
        joint.rotation = slerp(decode48(bytes + keyBeforeAt), decode48(bytes + keyAfterAt), u);
    } else {
        f32* out = kind == kTranslationKind ? joint.translation : joint.scale;
        const f32 v = 1.0f - u;
        for (int i = 0; i < 3; i++)
            out[i] = Gear::readF32(bytes + keyAfterAt + 4 * i) * u + Gear::readF32(bytes + keyBeforeAt + 4 * i) * v;
        out[3] = 1.0f;
    }
}

void Animation::evaluate(f32 time, const Skeleton& skeleton, std::vector<JointPose>& pose) const {
    const u32 numJoints = skeleton.numJoints();

    // 0xC34460: the bind pose (user channels would be set to 0 here)
    pose.assign(numJoints + 1, JointPose{});  // one spare slot, where the channels without a joint go
    for (u32 j = 0; j < numJoints; j++) pose[j] = skeleton.bindPose()[j];
    static thread_local std::vector<u16> joints[kListCount];  // (remap sizes and fills every list the pose reads)
    remap(skeleton, joints);
    const u8* bytes = blob_.data();

    // Constant channels: rotations (0xAAB620), translations and scales (0xAA9A80, w 1)
    for (u32 c = 0; c < counts_[0]; c++)
        pose[joints[0][c]].rotation = decode48(bytes + constR_ + kRotationKeyBytes * c);
    for (u32 c = 0; c < counts_[1]; c++)
        for (int i = 0; i < 3; i++)
            pose[joints[1][c]].translation[i] = Gear::readF32(bytes + constT_ + kVectorKeyBytes * c + 4 * i);
    for (u32 c = 0; c < counts_[2]; c++)
        for (int i = 0; i < 3; i++)
            pose[joints[2][c]].scale[i] = Gear::readF32(bytes + constS_ + kVectorKeyBytes * c + 4 * i);
    if (numFrameSets_ < 2) return;  // (0xAA3E90: frame sets only with 1 < +0x12 entries)

    Frame frame;
    if (!frameLocate(time, frame)) return;

    // Animated channels, rotations then translations then scales, each channel's keys after those of
    // the channels of its kind before it
    u32 channelBase = 0;
    for (int kind = 0; kind < kKindCount; kind++) {
        u32 run = 0;
        for (u32 c = 0; c < counts_[kFirstAnimatedList + kind]; c++) {
            keyInterpolate(frame, kind, c, channelBase + c, run, pose[joints[kFirstAnimatedList + kind][c]]);
            run += keyCount(frame, channelBase + c);
        }

        channelBase += counts_[kFirstAnimatedList + kind];
    }
}

JointPose Animation::evaluateJoint(f32 time, const Skeleton& skeleton, u32 index) const {
    // 0xAA45B0: the joint's bind pose, then its channels, found by comparing the lists' entries
    // (indices into the animation's hash table) with the joint index itself, not by hash: each
    // kind's constant list first (rotations padded to 8 entries, the others to 4), else its
    // animated list (with the same frame set and key bracketing as the whole pose's)
    JointPose joint = index < skeleton.numJoints() ? skeleton.bindPose()[index] : JointPose{};
    const u8* bytes = blob_.data();
    auto find = [&](int list) -> i32 {
        const size_t count =
            padded(counts_[list], list == kConstRotationList ? kConstRotationListPadding : kListPadding);
        for (size_t c = 0; c < count; c++)
            if (Gear::readU16(bytes + lists_[list] + kListEntryBytes * c) == index) return i32(c);
        return -1;
    };

    Frame frame;
    const bool animated = numFrameSets_ >= 2 && frameLocate(time, frame);
    u32 channelBase = 0;

    for (int kind = 0; kind < kKindCount; kind++) {
        const i32 constantChannel = find(kind);
        if (0 <= constantChannel && u32(constantChannel) < counts_[kind]) {
            if (kind == kRotationKind) {
                joint.rotation = decode48(bytes + constR_ + kRotationKeyBytes * size_t(constantChannel));
            } else {
                f32* out = kind == kTranslationKind ? joint.translation : joint.scale;
                const size_t at =
                    (kind == kTranslationKind ? constT_ : constS_) + kVectorKeyBytes * size_t(constantChannel);

                for (int i = 0; i < 3; i++) out[i] = Gear::readF32(bytes + at + 4 * i);
                out[3] = 1.0f;
            }
        } else if (animated) {
            const i32 animatedChannel = find(kFirstAnimatedList + kind);
            if (0 <= animatedChannel && u32(animatedChannel) < counts_[kFirstAnimatedList + kind]) {
                u32 run = 0;
                for (u32 c = 0; c < u32(animatedChannel); c++) run += keyCount(frame, channelBase + c);
                keyInterpolate(frame, kind, u32(animatedChannel), channelBase + u32(animatedChannel), run, joint);
            }
        }

        channelBase += counts_[kFirstAnimatedList + kind];
    }

    return joint;
}

namespace {

constexpr u32 kSkeletonTag = 0x45533033;  // 'ES03'

// The ES03 block: its smallest size, the header fields and the size of one joint's record
constexpr int kSkeletonMinSize = 0x28;  // the header
constexpr int kSkeletonJointCountAt = 0x10;  // u16 the joints
constexpr int kSkeletonUserChannelCountAt = 0x12;  // u16 the user channels
constexpr int kSkeletonBindPoseAt = 0x18;  // the self-relative offset of the bind pose
constexpr int kSkeletonHashesAt = 0x20;  // the self-relative offset of the joint name hashes
constexpr int kJointRecordBytes = 48;  // rotation (4 floats), translation (4), scale (4)
constexpr int kJointTranslationAt = 16;  // in the record
constexpr int kJointScaleAt = 32;  // in the record
constexpr int kHashBytes = 4;  // one hash

// A self-relative offset (0 = none)
size_t rel(std::span<const u8> bytes, size_t at) {
    const u32 offset = Gear::readU32(bytes.data() + at);
    return offset ? at + offset : 0;
}

}  // namespace

Skeleton Skeleton::parse(std::span<const u8> blob) {
    if (blob.size() < kSkeletonMinSize || Gear::readU32(blob.data()) != kSkeletonTag)
        throw Gear::LoadError("not an Edge skeleton (ES03)");

    Skeleton skeleton;
    const u32 numJoints = Gear::readU16(blob.data() + kSkeletonJointCountAt);
    skeleton.numUserChannels_ = Gear::readU16(blob.data() + kSkeletonUserChannelCountAt);

    const size_t bindPoseAt = rel(blob, kSkeletonBindPoseAt);
    const size_t hashesAt = rel(blob, kSkeletonHashesAt);
    if (!bindPoseAt || !hashesAt || bindPoseAt + kJointRecordBytes * size_t(numJoints) > blob.size() ||
        hashesAt + kHashBytes * size_t(numJoints) > blob.size())
        throw Gear::LoadError("ES03: bind pose or hashes out of the block");

    skeleton.bind_.resize(numJoints);
    skeleton.hashes_.resize(numJoints);
    for (u32 j = 0; j < numJoints; j++) {
        const u8* record = blob.data() + bindPoseAt + kJointRecordBytes * j;
        JointPose& joint = skeleton.bind_[j];
        joint.rotation = {Gear::readF32(record), Gear::readF32(record + 4), Gear::readF32(record + 8),
                          Gear::readF32(record + 12)};
        for (int i = 0; i < 4; i++) {
            joint.translation[i] = Gear::readF32(record + kJointTranslationAt + 4 * i);
            joint.scale[i] = Gear::readF32(record + kJointScaleAt + 4 * i);
        }

        skeleton.hashes_[j] = Gear::readU32(blob.data() + hashesAt + kHashBytes * j);
    }

    return skeleton;
}

}  // namespace LyN::EdgeAnimation
