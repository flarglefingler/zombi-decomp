#include "edge/animation.h"

#include <cmath>

#include "core/bytes.h"
#include "core/log.h"
#include "edge/quaternion.h"

namespace edge {

namespace {

constexpr u32 kTag = 0x45413035;  // 'EA05', checked at 0xC348CA

size_t rel(const std::vector<u8>& b, size_t at) {
    const u32 v = core::readU32(b.data() + at);
    return v ? at + v : 0;
}

size_t padded(size_t n, size_t m) { return (n + m - 1) & ~(m - 1); }

}  // namespace

Animation Animation::parse(std::vector<u8> blob) {
    if (blob.size() < 0x70 || core::readU32(blob.data()) != kTag) throw core::LoadError("edgeAnim: unexpected animation tag");
    Animation a;
    const u8* p = blob.data();
    a.duration_ = core::readF32(p + 0x04);
    a.frequency_ = core::readF32(p + 0x08);
    a.headerSize_ = core::readU16(p + 0x0C);
    a.numHashes_ = core::readU16(p + 0x0E);
    a.numFrameSets_ = core::readU16(p + 0x12);
    for (int i = 0; i < 8; i++) a.counts_[i] = core::readU16(p + 0x16 + 2 * i);
    if (p[0x26]) throw core::LoadError(core::format("edgeAnim: bit-packed channels (flags %02X) aren't implemented", p[0x26]));
    a.weightsSize_ = core::readU32(p + 0x28);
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
        (a.numFrameSets_ && (!within(a.setOffsets_, 8 * size_t(a.numFrameSets_)) || !within(a.setTable_, 4 * size_t(a.numFrameSets_)))))
        throw core::LoadError("edgeAnim: a block is out of the animation");
    a.blob_ = std::move(blob);
    return a;
}

u32 Animation::animHash(u16 index) const {
    // The channel lists' padding entries index one past the table (numHashes): the exe reads the
    // word that follows it (0 in the shipped files, so they match no joint)
    const size_t at = hashes_ + 4 * size_t(index);
    return at + 4 <= blob_.size() ? core::readU32(blob_.data() + at) : 0;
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
            const u32 h = animHash(core::readU16(blob_.data() + lists_[list] + 2 * c));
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

void Animation::evaluate(f32 time, const Skeleton& skeleton, std::vector<JointPose>& pose) const {
    const u32 numJoints = skeleton.numJoints();
    // 0xC34460: the bind pose (user channels would be set to 0 here)
    pose.assign(numJoints + 1, JointPose{});
    for (u32 j = 0; j < numJoints; j++) pose[j] = skeleton.bindPose()[j];
    std::vector<u16> joints[8];
    remap(skeleton, joints);
    const u8* b = blob_.data();

    // Constant channels: rotations (0xAAB620), translations and scales (0xAA9A80, w 1)
    for (u32 c = 0; c < counts_[0]; c++) pose[joints[0][c]].rotation = decode48(b + constR_ + 6 * c);
    for (u32 c = 0; c < counts_[1]; c++)
        for (int i = 0; i < 3; i++) pose[joints[1][c]].translation[i] = core::readF32(b + constT_ + 12 * c + 4 * i);
    for (u32 c = 0; c < counts_[2]; c++)
        for (int i = 0; i < 3; i++) pose[joints[2][c]].scale[i] = core::readF32(b + constS_ + 12 * c + 4 * i);
    if (numFrameSets_ < 2) return;  // (0xAA3E90: frame sets only with 1 < +0x12 entries)

    // 0xC34750, stage 1: the frame (SSE, clamped at 0) and its frame set, by binary search over the
    // sets' first frames (the last entry is never chosen)
    f32 frame = time * frequency_;
    if (0.0f > frame) frame = 0.0f;
    const u16 whole = u16(i32(frame));  // cvttss2si, then the low word
    u32 lo = 0, hi = u32(numFrameSets_) - 1;
    if (1 < hi) {
        do {
            const u32 mid = (lo + hi) >> 1;
            if (core::readU16(b + setTable_ + 4 * mid) <= whole)
                lo = mid;
            else
                hi = mid;
        } while (lo + 1 < hi);
    }
    const u32 first = core::readU16(b + setTable_ + 4 * lo);
    const u32 n = core::readU16(b + setTable_ + 4 * lo + 2);
    // Stage 3 (x87): the frame in the set, truncated, and the fraction, exact before its rounding
    // to f32; past the set's last intermediate frame, the last frame
    const f64 inSet = f64(frame) - f64(first);
    u32 idx = u32(i64(inSet));
    f32 frac = f32(inSet - f64(idx));
    if (idx > n) {
        idx = n;
        frac = 1.0f;
    }

    // 0xAA3E90: the frame set's blocks (offsets from the animation's start, which is 16-aligned)
    const size_t set = core::readU32(b + setOffsets_ + 8 * lo + 4);
    u16 s[8];
    for (int i = 0; i < 8; i++) s[i] = core::readU16(b + set + 2 * i);
    const size_t firstR = set + 16, firstT = firstR + s[0], firstS = firstT + s[1], firstU = firstS + s[2];
    const size_t bits = firstU + s[3];
    const u32 numAnimated = u32(counts_[4]) + counts_[5] + counts_[6] + counts_[7];
    const size_t keysR = bits + ((numAnimated * n + 7) >> 3), keysT = keysR + s[4], keysS = keysT + s[5];
    const size_t keysU = (keysS + s[6] + 3) & ~size_t(3);
    const size_t next = (keysU + s[7] + 15) & ~size_t(15);
    u16 ns[3];
    for (int i = 0; i < 3; i++) ns[i] = core::readU16(b + next + 2 * i);
    const size_t lastR = next + 16, lastT = lastR + ns[0], lastS = lastT + ns[1];
    if (lastS + ns[2] > blob_.size()) {
        LOG_WARN("edgeAnim: frame set %u is out of the animation", lo);
        return;
    }

    // Animated channels: each channel's n key bits (big-endian, most significant first; bit p set:
    // frame p + 1 of the set has a key) bracket the frame; the keys of a channel follow those of
    // the channels before it (0xAA9B70 rotations, 0xAA8700 translations and scales)
    auto keyBit = [&](u32 channel, u32 p) {
        const u32 at = channel * n + p;
        return (b[bits + (at >> 3)] >> (7 - (at & 7))) & 1u;
    };
    const size_t firstBlock[3] = {firstR, firstT, firstS}, keysBlock[3] = {keysR, keysT, keysS}, lastBlock[3] = {lastR, lastT, lastS};
    u32 channelBase = 0;
    for (int kind = 0; kind < 3; kind++) {
        const size_t stride = kind == 0 ? 6 : 12;
        u32 run = 0;
        for (u32 c = 0; c < counts_[4 + kind]; c++) {
            const u32 ch = channelBase + c;
            u32 total = 0, before = 0;
            for (u32 p = 0; p < n; p++) {
                const u32 k = keyBit(ch, p);
                total += k;
                if (p < idx) before += k;
            }
            u32 f0 = 0, f1 = n + 1;
            for (u32 p = idx; p-- > 0;)
                if (keyBit(ch, p)) {
                    f0 = p + 1;
                    break;
                }
            for (u32 p = idx; p < n; p++)
                if (keyBit(ch, p)) {
                    f1 = p + 1;
                    break;
                }
            const size_t k0 = before == 0 ? firstBlock[kind] + stride * c : keysBlock[kind] + stride * (run + before - 1);
            const size_t k1 = before == total ? lastBlock[kind] + stride * c : keysBlock[kind] + stride * (run + before);
            const f32 fromKey = f32(i32(idx - f0)), toKey = f32(i32(f1 - idx));
            const f32 u = (fromKey + frac) / (toKey + fromKey);
            JointPose& jp = pose[joints[4 + kind][c]];
            if (kind == 0) {
                jp.rotation = slerp(decode48(b + k0), decode48(b + k1), u);
            } else {
                f32* out = kind == 1 ? jp.translation : jp.scale;
                const f32 v = 1.0f - u;
                for (int i = 0; i < 3; i++) out[i] = core::readF32(b + k1 + 4 * i) * u + core::readF32(b + k0 + 4 * i) * v;
                out[3] = 1.0f;
            }
            run += total;
        }
        channelBase += counts_[4 + kind];
    }
}

}  // namespace edge
