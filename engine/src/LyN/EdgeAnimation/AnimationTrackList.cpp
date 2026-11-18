#include "EdgeAnimation/AnimationTrackList.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "EdgeAnimation/EdgeAnimation.h"

// AnimationTrackList (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AnimationTrackList.cpp            (no class of its own)
//   Blend.cpp                         (no class of its own)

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

namespace {

// A command of the list: 2 evaluate a leaf, 3 blend the top two poses by a branch
struct Command {
    u16 op = 0;
    u16 index = 0;
};

// 0xC34E40: the branch's children, then the branch (post-order); a leaf is command 2 (5 when its
// flags have 0x6), and a leaf or branch with flag 0x1 is followed by a command 4
void build(u16 branch, std::span<const Branch> branches, std::span<const Leaf> leaves, std::vector<Command>& out) {
    const Branch& br = branches[branch];
    for (u16 child : {br.left, br.right}) {
        if (child & kBranch) {
            build(child & ~kBranch, branches, leaves, out);
        } else if (child & kLeaf) {
            const u16 leaf = child & ~kLeaf;
            // A leaf with flags (stored poses, command 4) isn't implemented (OT-0580)
            out.push_back({2, leaf});
        }
    }

    // A branch with flag 1 (command 4) isn't implemented (OT-0580)
    out.push_back({3, branch});
}

// A pose on the job's stack (0xC34750): the joints (plus the spare slot) and, when its flag word
// has bit 0, a weight byte per joint. A leaf whose animation has weights copies them in raw
// (memcpy of the +0x28 bytes, set |= 3); one without clears the flag. A blend always leaves its
// result flagged, with the weights it computed.
struct Pose {
    std::vector<JointPose> joints;
    std::vector<u8> weights;
    bool weighted = false;
};

constexpr f32 kByteToUnit = 0.003921569f;  // 0xC6A7B0: 1/255 as the job holds it (255 × it is exactly 1.0f)

// 0xC35410, operation 0: per joint, from the two poses' weights wA, wB (a pose without weights
// weighs 0xFF everywhere; the bytes times 1/255 give fA, fB), the blend's α is rescaled to
//     α' = (fA < fB ? fA·α + fB − fA : fB·α) / max(fA, fB)         (rcpps and a Newton step)
// and by which side has weight:
//   both (> 0): rotation slerped from left to right by α' (Edge's slerp), translations and scales
//               lerped; the new weight is int((α'·fB + (1 − α')·fA) × 255), clamped to 0..255;
//   only the left: the left joint, weight wA; only the right: the right joint, weight wB;
//   neither: rotation (0, 0, 0, 1), translation 0, scale 1, weight 0.
// The result replaces the left pose, flagged as weighted. With both poses at 0xFF everywhere (no
// weights) α' = α and every new weight is 255.
void blend(Pose& left, const Pose& right, f32 alpha) {
    const size_t joints = left.joints.size();

    // The weights are written over the left pose's own: each joint's is read before it is written, and a pose
    // without weights reads none
    std::vector<u8>& weights = left.weights;
    weights.resize(joints);
    for (size_t j = 0; j < joints; j++) {
        const u8 wA = left.weighted ? left.weights[j] : 0xFF;
        const u8 wB = right.weighted ? right.weights[j] : 0xFF;
        JointPose& l = left.joints[j];
        const JointPose& r = right.joints[j];

        if (wA > 0 && wB > 0) {
            const f32 fA = f32(wA) * kByteToUnit, fB = f32(wB) * kByteToUnit;
            const f32 m = fA < fB ? fB : fA;  // maxps
            const f32 k = rcpEstimate(m);
            const f32 kk = ((-m * k) * k + k) + k;
            const f32 a = (fA < fB ? ((fA * alpha + fB) - fA) : fB * alpha) * kk;
            const f32 b = 1.0f - a;

            l.rotation = slerp(l.rotation, r.rotation, a);
            for (int i = 0; i < 3; i++) {
                l.translation[i] = l.translation[i] * b + r.translation[i] * a;
                l.scale[i] = l.scale[i] * b + r.scale[i] * a;
            }

            l.translation[3] = l.scale[3] = 1.0f;
            const i32 w = i32((a * fB + b * fA) * 255.0f);
            weights[j] = u8(w < 0 ? 0 : (w > 255 ? 255 : w));
        } else if (wA > 0) {
            weights[j] = wA;
        } else if (wB > 0) {
            l = r;
            weights[j] = wB;
        } else {
            l = JointPose{};
            weights[j] = 0;
        }
    }

    left.weighted = true;
}

// 0xC2E3A0's per-joint matrix: the rotation normalised (rsqrtps and a Newton step), rows X, Y, Z
// scaled, T the translation. The branch for a joint weighed between 0 and 0xFF multiplies the
// Newton term by the component first, (k · c) · r, where the others have (k · r) · c.
Matrix jointMatrix(const JointPose& p, bool weighedBetween = false) {
    const Quat& q = p.rotation;
    const f32 len = (q.w * q.w + q.y * q.y) + (q.z * q.z + q.x * q.x);
    const f32 r = rsqrtEstimate(len);

    auto unit = [&](f32 c) {
        const f32 k = 0.5f - r * r * len * 0.5f;
        return weighedBetween ? (k * c) * r + c * r : k * r * c + r * c;
    };

    const f32 x = unit(q.x), y = unit(q.y), z = unit(q.z), w = unit(q.w);
    const f32 x2 = x + x, y2 = y + y, z2 = z + z;
    const f32 sx = p.scale[0], sy = p.scale[1], sz = p.scale[2];

    return {sx * ((1.0f - z2 * z) - y2 * y),
            sx * (x * y2 + z2 * w),
            sx * (z * x2 - y2 * w),
            sx * 0.0f,
            sy * (x * y2 - z2 * w),
            sy * ((1.0f - x2 * x) - z2 * z),
            sy * (y * z2 + x2 * w),
            sy * 0.0f,
            sz * (z * x2 + y2 * w),
            sz * (y * z2 - x2 * w),
            sz * ((1.0f - y2 * y) - x2 * x),
            sz * 0.0f,
            p.translation[0],
            p.translation[1],
            p.translation[2],
            1.0f};
}

// 0xC2E3A0, a joint with weight w strictly between 0 and 0xFF: the pose's joint towards the
// skeleton's bind pose. t = w/255; the rotations are slerped from the bind pose (negated when the
// dot product is negative) with the C library's acos and sin (__libm_sse2_acosf, __libm_sse2_sinf:
// not Edge's polynomials), the bind pose's coefficient first: coefficients sin((1 - t)θ)/sin θ for
// the bind pose and sin(tθ)/sin θ for the pose, or 1 - t and t from d = 0.999; the translations and
// scales are bind + (pose - bind) · t. The slerp isn't normalised here (the matrix does).
JointPose towardsBind(const JointPose& pose, const JointPose& bind, u8 weight) {
    const f32 t = f32(weight) * kByteToUnit;
    const Quat& p = pose.rotation;
    Quat b = bind.rotation;
    f32 d = ((b.x * p.x + b.y * p.y) + b.z * p.z) + b.w * p.w;

    if (d < 0.0f) {
        d = -d;
        b = {-b.x, -b.y, -b.z, -b.w};
    }

    f32 cBind, cPose;
    if (0.999f <= d) {
        cBind = 1.0f - t;
        cPose = t;
    } else {
        const f32 theta = std::acos(d);
        const f32 inv = 1.0f / std::sin(theta);
        cBind = std::sin((1.0f - t) * theta) * inv;
        cPose = std::sin(theta * t) * inv;
    }

    JointPose out;
    out.rotation = {p.x * cPose + b.x * cBind, p.y * cPose + b.y * cBind, p.z * cPose + b.z * cBind,
                    p.w * cPose + b.w * cBind};
    for (int i = 0; i < 3; i++) {
        out.translation[i] = bind.translation[i] + (pose.translation[i] - bind.translation[i]) * t;
        out.scale[i] = bind.scale[i] + (pose.scale[i] - bind.scale[i]) * t;
    }

    out.translation[3] = out.scale[3] = 1.0f;
    return out;
}

// Row i of l × P: (l[i].y·P.Y + l[i].x·P.X) + l[i].z·P.Z, plus P.T for the translation row
Matrix compose(const Matrix& l, const Matrix& P) {
    Matrix o{};
    for (int i = 0; i < 4; i++)
        for (int c = 0; c < 4; c++) {
            f32 v = (l[4 * i + 1] * P[4 + c] + l[4 * i] * P[c]) + l[4 * i + 2] * P[8 + c];
            if (i == 3) v = v + P[12 + c];
            o[4 * i + c] = v;
        }

    return o;
}

}  // namespace

void evaluate(std::span<const Branch> branches, std::span<const Leaf> leaves, const Skeleton& skeleton,
              std::span<const i32> parents, std::vector<Matrix>& local, std::vector<Matrix>& owner) {

    // 0xC34F70: the root is branch 0, or leaf 0 when there are no branches. (The command list and the pose stack
    // are kept between calls: a pose keeps its vectors, and a pop only lowers the depth.)
    static thread_local std::vector<Command> commands;
    static thread_local std::vector<Pose> stack;
    commands.clear();
    size_t depth = 0;
    if (!branches.empty())
        build(0, branches, leaves, commands);
    else if (!leaves.empty())
        commands.push_back({2, 0});

    // 0xC34750: the commands on a stack of poses
    for (const Command& c : commands) {
        if (c.op == 2) {
            const Leaf& leaf = leaves[c.index];
            if (depth == stack.size()) stack.emplace_back();
            Pose& pose = stack[depth++];
            pose.weights.clear();
            pose.weighted = false;
            leaf.animation->evaluate(leaf.time, skeleton, pose.joints);
            if (leaf.animation->hasJointWeights()) {
                // The animation's weight bytes copied raw, one per joint of the skeleton (the pose is flagged)
                const std::span<const u8> bytes = leaf.animation->jointWeights();
                pose.weights.assign(pose.joints.size(), 0xFF);
                std::copy_n(bytes.begin(), std::min(bytes.size(), pose.weights.size()), pose.weights.begin());
                pose.weighted = true;
            }
        } else {
            const Branch& br = branches[c.index];
            if (depth < 2) return;
            // A relative blend (operations 1..6) isn't implemented (OT-0580)
            blend(stack[depth - 2], stack[depth - 1], br.alpha);
            depth--;
        }
    }

    if (depth == 0) return;

    // The top pose's joint matrices, joint by joint in bone order. With weights (the pose's flag
    // bits 0 or 1) a joint weighed 0xFF is the pose's, 0 the skeleton's bind pose, any other the
    // pose's towards the bind pose
    const Pose& top = stack[depth - 1];
    const std::vector<JointPose>& pose = top.joints;
    const u32 numJoints = skeleton.numJoints();

    local.resize(numJoints);
    owner.resize(numJoints);
    for (u32 j = 0; j < numJoints; j++) {
        const u8 weight = top.weighted ? top.weights[j] : 0xFF;
        if (weight == 0xFF)
            local[j] = jointMatrix(pose[j]);
        else if (weight == 0)
            local[j] = jointMatrix(skeleton.bindPose()[j]);
        else
            local[j] = jointMatrix(towardsBind(pose[j], skeleton.bindPose()[j], weight), true);
        const i32 parent = j < parents.size() ? parents[j] : -1;
        owner[j] = parent < 0 ? local[j] : compose(local[j], owner[size_t(parent)]);
    }
}

}  // namespace LyN::EdgeAnimation
