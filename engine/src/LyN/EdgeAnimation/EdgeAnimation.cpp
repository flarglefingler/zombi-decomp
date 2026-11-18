#include "EdgeAnimation/EdgeAnimation.h"

#include <cmath>

#include "Gear/Bytes.h"
#include "Gear/Logging/Log.h"

// EdgeAnimation (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   EdgeAnimation.cpp                 (no class of its own)
//   EdgeSkeleton.cpp                  (no class of its own)

namespace LyN::EdgeAnimation {

namespace {

constexpr u32 kTag = 0x45413035;  // 'EA05', checked at 0xC348CA

size_t rel(const std::vector<u8>& b, size_t at) {
    const u32 v = Gear::readU32(b.data() + at);
    return v ? at + v : 0;
}

size_t padded(size_t n, size_t m) { return (n + m - 1) & ~(m - 1); }

}  // namespace

Animation Animation::parse(std::vector<u8> blob) {
    if (blob.size() < 0x70 || Gear::readU32(blob.data()) != kTag)
        throw Gear::LoadError("edgeAnim: unexpected animation tag");
    Animation a;
    const u8* p = blob.data();
    a.duration_ = Gear::readF32(p + 0x04);
    a.frequency_ = Gear::readF32(p + 0x08);
    a.headerSize_ = Gear::readU16(p + 0x0C);
    a.numHashes_ = Gear::readU16(p + 0x0E);
    a.numFrameSets_ = Gear::readU16(p + 0x12);
    for (int i = 0; i < 8; i++) a.counts_[i] = Gear::readU16(p + 0x16 + 2 * i);
    if (p[0x26])
        throw Gear::LoadError(Gear::format("edgeAnim: bit-packed channels (flags %02X) aren't implemented", p[0x26]));
    a.weightsSize_ = Gear::readU32(p + 0x28);
    a.weightsAt_ = Gear::readU32(p + 0x34);
    if (a.weightsSize_ && size_t(a.weightsAt_) + a.weightsSize_ > blob.size())
        throw Gear::LoadError("edgeAnim: the joint weights are out of the animation");
    a.hashes_ = rel(blob, 0x60);
    size_t at = 0x70;
    for (int i = 0; i < 8; i++) {
        a.lists_[i] = at;
        at += padded(a.counts_[i], i == 0 ? 8 : 4) * 2;
    }

    a.constR_ = rel(blob, 0x40);
    a.constT_ = rel(blob, 0x44);
    a.constS_ = rel(blob, 0x48);
    a.setOffsets_ = rel(blob, 0x38);
    a.setTable_ = rel(blob, 0x3C);
    const size_t size = blob.size();
    auto within = [&](size_t off, size_t n) { return off && off + n <= size; };
    if (at > size || !within(a.hashes_, 4 * size_t(a.numHashes_)) ||
        (a.counts_[0] && !within(a.constR_, 6 * size_t(a.counts_[0]))) ||
        (a.counts_[1] && !within(a.constT_, 12 * size_t(a.counts_[1]))) ||
        (a.counts_[2] && !within(a.constS_, 12 * size_t(a.counts_[2]))) ||
        (a.numFrameSets_ &&
         (!within(a.setOffsets_, 8 * size_t(a.numFrameSets_)) || !within(a.setTable_, 4 * size_t(a.numFrameSets_)))))
        throw Gear::LoadError("edgeAnim: a block is out of the animation");
    a.blob_ = std::move(blob);

    return a;
}

u32 Animation::animHash(u16 index) const {
    // The channel lists' padding entries index one past the table (numHashes): the exe reads the
    // word that follows it (0 in the shipped files, so they match no joint)
    const size_t at = hashes_ + 4 * size_t(index);
    return at + 4 <= blob_.size() ? Gear::readU32(blob_.data() + at) : 0;
}

void Animation::remap(const Skeleton& skeleton, std::vector<u16> joints[8]) const {
    // 0xC376C0: the rotation, translation and scale lists, constant then animated (the user lists
    // aren't mapped). 0xC37620: the search for a channel's hash resumes where the last one was
    // found and restarts at 0 after a miss; a miss is the spare slot numJoints.
    const std::vector<u32>& skel = skeleton.hashes();
    const u32 numJoints = skeleton.numJoints();
    for (int list : {0, 1, 2, 4, 5, 6}) {
        const size_t n = padded(counts_[list], list == 0 ? 8 : 4);
        joints[list].resize(n);
        u32 search = 0;
        for (size_t c = 0; c < n; c++) {
            const u32 h = animHash(Gear::readU16(blob_.data() + lists_[list] + 2 * c));
            while (search < numJoints && skel[search] != h) search++;
            if (search == numJoints) {
                joints[list][c] = u16(numJoints);
                search = 0;
            } else {
                joints[list][c] = u16(search);
            }
        }
    }
}

bool Animation::frameLocate(f32 time, Frame& f) const {
    // 0xC34750, stage 1: the frame (SSE, clamped at 0) and its frame set, by binary search over the
    // sets' first frames (the last entry is never chosen)
    const u8* b = blob_.data();
    f32 frame = time * frequency_;
    if (0.0f > frame) frame = 0.0f;
    const u16 whole = u16(i32(frame));  // cvttss2si, then the low word
    u32 lo = 0, hi = u32(numFrameSets_) - 1;
    if (1 < hi) {
        do {
            const u32 mid = (lo + hi) >> 1;
            if (Gear::readU16(b + setTable_ + 4 * mid) <= whole)
                lo = mid;
            else
                hi = mid;
        } while (lo + 1 < hi);
    }

    const u32 first = Gear::readU16(b + setTable_ + 4 * lo);
    f.n = Gear::readU16(b + setTable_ + 4 * lo + 2);

    // Stage 3 (x87): the frame in the set, truncated, and the fraction, exact before its rounding
    // to f32; past the set's last intermediate frame, the last frame
    const f64 inSet = f64(frame) - f64(first);
    f.idx = u32(i64(inSet));
    f.frac = f32(inSet - f64(f.idx));
    if (f.idx > f.n) {
        f.idx = f.n;
        f.frac = 1.0f;
    }

    // 0xAA3E90: the frame set's blocks (offsets from the animation's start, which is 16-aligned)
    const size_t set = Gear::readU32(b + setOffsets_ + 8 * lo + 4);
    u16 sz[8];
    for (int i = 0; i < 8; i++) sz[i] = Gear::readU16(b + set + 2 * i);
    f.first[0] = set + 16;
    f.first[1] = f.first[0] + sz[0];
    f.first[2] = f.first[1] + sz[1];
    const size_t firstU = f.first[2] + sz[2];
    f.bits = firstU + sz[3];
    const u32 numAnimated = u32(counts_[4]) + counts_[5] + counts_[6] + counts_[7];
    f.keys[0] = f.bits + ((numAnimated * f.n + 7) >> 3);
    f.keys[1] = f.keys[0] + sz[4];
    f.keys[2] = f.keys[1] + sz[5];
    const size_t keysU = (f.keys[2] + sz[6] + 3) & ~size_t(3);
    const size_t next = (keysU + sz[7] + 15) & ~size_t(15);
    u16 ns[3];

    for (int i = 0; i < 3; i++) ns[i] = Gear::readU16(b + next + 2 * i);
    f.last[0] = next + 16;
    f.last[1] = f.last[0] + ns[0];
    f.last[2] = f.last[1] + ns[1];
    if (f.last[2] + ns[2] > blob_.size()) {
        Gear::logCoded("Edge", Gear::Severity::Warning, 9001, "frame set %u is out of the animation", lo);
        return false;
    }

    return true;
}

u32 Animation::keyBit(const Frame& f, u32 channel, u32 p) const {
    // A channel's n key bits, big-endian, most significant first; bit p set: frame p + 1 of the set
    // has a key
    const u32 at = channel * f.n + p;
    return (blob_[f.bits + (at >> 3)] >> (7 - (at & 7))) & 1u;
}

u32 Animation::keyCount(const Frame& f, u32 channel) const {
    u32 total = 0;
    for (u32 p = 0; p < f.n; p++) total += keyBit(f, channel, p);
    return total;
}

void Animation::keyInterpolate(const Frame& f, int kind, u32 c, u32 channel, u32 run, JointPose& jp) const {
    // One animated channel (0xAA9B70 rotations, 0xAA8700 translations and scales): its key bits
    // bracket the frame; its keys follow the `run` keys of the channels of its kind before it
    const u8* b = blob_.data();
    const size_t stride = kind == 0 ? 6 : 12;
    u32 total = 0, before = 0;

    for (u32 p = 0; p < f.n; p++) {
        const u32 k = keyBit(f, channel, p);
        total += k;
        if (p < f.idx) before += k;
    }

    u32 f0 = 0, f1 = f.n + 1;
    for (u32 p = f.idx; p-- > 0;)
        if (keyBit(f, channel, p)) {
            f0 = p + 1;
            break;
        }
    for (u32 p = f.idx; p < f.n; p++)
        if (keyBit(f, channel, p)) {
            f1 = p + 1;
            break;
        }
    const size_t k0 = before == 0 ? f.first[kind] + stride * c : f.keys[kind] + stride * (run + before - 1);
    const size_t k1 = before == total ? f.last[kind] + stride * c : f.keys[kind] + stride * (run + before);
    const f32 fromKey = f32(i32(f.idx - f0)), toKey = f32(i32(f1 - f.idx));
    const f32 u = (fromKey + f.frac) / (toKey + fromKey);

    if (kind == 0) {
        jp.rotation = slerp(decode48(b + k0), decode48(b + k1), u);
    } else {
        f32* out = kind == 1 ? jp.translation : jp.scale;
        const f32 v = 1.0f - u;
        for (int i = 0; i < 3; i++) out[i] = Gear::readF32(b + k1 + 4 * i) * u + Gear::readF32(b + k0 + 4 * i) * v;
        out[3] = 1.0f;
    }
}

void Animation::evaluate(f32 time, const Skeleton& skeleton, std::vector<JointPose>& pose) const {
    const u32 numJoints = skeleton.numJoints();

    // 0xC34460: the bind pose (user channels would be set to 0 here)
    pose.assign(numJoints + 1, JointPose{});
    for (u32 j = 0; j < numJoints; j++) pose[j] = skeleton.bindPose()[j];
    static thread_local std::vector<u16> joints[8];  // (remap sizes and fills every list the pose reads)
    remap(skeleton, joints);
    const u8* b = blob_.data();

    // Constant channels: rotations (0xAAB620), translations and scales (0xAA9A80, w 1)
    for (u32 c = 0; c < counts_[0]; c++) pose[joints[0][c]].rotation = decode48(b + constR_ + 6 * c);
    for (u32 c = 0; c < counts_[1]; c++)
        for (int i = 0; i < 3; i++) pose[joints[1][c]].translation[i] = Gear::readF32(b + constT_ + 12 * c + 4 * i);
    for (u32 c = 0; c < counts_[2]; c++)
        for (int i = 0; i < 3; i++) pose[joints[2][c]].scale[i] = Gear::readF32(b + constS_ + 12 * c + 4 * i);
    if (numFrameSets_ < 2) return;  // (0xAA3E90: frame sets only with 1 < +0x12 entries)
    Frame f;
    if (!frameLocate(time, f)) return;

    // Animated channels, rotations then translations then scales, each channel's keys after those of
    // the channels of its kind before it
    u32 channelBase = 0;
    for (int kind = 0; kind < 3; kind++) {
        u32 run = 0;
        for (u32 c = 0; c < counts_[4 + kind]; c++) {
            keyInterpolate(f, kind, c, channelBase + c, run, pose[joints[4 + kind][c]]);
            run += keyCount(f, channelBase + c);
        }

        channelBase += counts_[4 + kind];
    }
}

JointPose Animation::evaluateJoint(f32 time, const Skeleton& skeleton, u32 index) const {
    // 0xAA45B0: the joint's bind pose, then its channels, found by comparing the lists' entries
    // (indices into the animation's hash table) with the joint index itself, not by hash: each
    // kind's constant list first (rotations padded to 8 entries, the others to 4), else its
    // animated list (with the same frame set and key bracketing as the whole pose's)
    JointPose jp = index < skeleton.numJoints() ? skeleton.bindPose()[index] : JointPose{};
    const u8* b = blob_.data();
    auto find = [&](int list) -> i32 {
        const size_t n = padded(counts_[list], list == 0 ? 8 : 4);
        for (size_t c = 0; c < n; c++)
            if (Gear::readU16(b + lists_[list] + 2 * c) == index) return i32(c);
        return -1;
    };
    Frame f;
    const bool animated = numFrameSets_ >= 2 && frameLocate(time, f);
    u32 channelBase = 0;

    for (int kind = 0; kind < 3; kind++) {
        const i32 cc = find(kind);
        if (0 <= cc && u32(cc) < counts_[kind]) {
            if (kind == 0) {
                jp.rotation = decode48(b + constR_ + 6 * size_t(cc));
            } else {
                f32* out = kind == 1 ? jp.translation : jp.scale;
                const size_t at = (kind == 1 ? constT_ : constS_) + 12 * size_t(cc);
                for (int i = 0; i < 3; i++) out[i] = Gear::readF32(b + at + 4 * i);
                out[3] = 1.0f;
            }
        } else if (animated) {
            const i32 ca = find(4 + kind);
            if (0 <= ca && u32(ca) < counts_[4 + kind]) {
                u32 run = 0;
                for (u32 c = 0; c < u32(ca); c++) run += keyCount(f, channelBase + c);
                keyInterpolate(f, kind, u32(ca), channelBase + u32(ca), run, jp);
            }
        }

        channelBase += counts_[4 + kind];
    }

    return jp;
}

namespace {
constexpr u32 kSkeletonTag = 0x45533033;  // 'ES03'

// A self-relative offset (0 = none)
size_t rel(std::span<const u8> b, size_t at) {
    const u32 v = Gear::readU32(b.data() + at);
    return v ? at + v : 0;
}
}  // namespace

Skeleton Skeleton::parse(std::span<const u8> b) {
    if (b.size() < 0x28 || Gear::readU32(b.data()) != kSkeletonTag)
        throw Gear::LoadError("not an Edge skeleton (ES03)");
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
