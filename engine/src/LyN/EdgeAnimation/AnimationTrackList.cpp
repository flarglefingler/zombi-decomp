#include "EdgeAnimation/AnimationTrackList.h"

#include <algorithm>
#include <bit>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "EdgeAnimation/EdgeAnimation.h"

// The track list reader and the animation job: two parts in this order:
//   AnimationTrackList::load   reads a .trl (TRL_): its flags, its signal lists and its Edge animation
//   evaluate (with its helpers) the animation job: the leaves and branches of a blend tree become a command list, the
//                              commands run on a stack of poses (evaluate a leaf, blend the top two: blend), and the
//                              top pose becomes the joint matrices (jointMatrix, towardsBind, compose)
// Was: AnimationTrackList.cpp (AnimationTrackList), Blend.cpp (the job).
// Specified by docs/formats/animation.md 1.4, 2.2, 2.3 and 3.6. Built with -ffp-contract=off (the blend and the joint
// matrices keep the runtime's exact float operations: keep the shape of every expression).

namespace LyN::EdgeAnimation {

namespace {

// The track list file (docs/formats/animation.md 1.4)
constexpr u32 kFirstVersionWithoutEventTracks = 0x21;  // the versions below carry event tracks, which are not read
constexpr u32 kLastVersionWithoutSoundBank = 0x21;     // a sound signal has m_soundBank above this version
constexpr u32 kFirstVersionWithSpeed = 0x20;           // m_speed follows the animation from this version
constexpr u32 kFlagSignals = 2;                        // m_Flags: the signal lists follow
constexpr u16 kSignalBlockVersionMarker = 0xC0DE;      // dummy_default: a u32 version follows it (0x797730)
constexpr u32 kSignalTypeId = 0;                       // a signal's type 0 is an id, anything else a sound
constexpr size_t kVersionBytes = 4;                    // the u32 version after the marker
constexpr size_t kIsEdgeAnimOrigBytes = 4;             // the u32 isEdgeAnimOrig flag

// A command of the list: 2 evaluate a leaf, 3 blend the top two poses by a branch
constexpr u16 kCommandEvaluateLeaf = 2;
constexpr u16 kCommandBlend = 3;

// A pose's weight byte: 0xFF is the whole pose (also what a pose without weights has everywhere), 0 none of it
constexpr u8 kFullWeight = 0xFF;
constexpr f32 kFullWeightFloat = 255.0f;  // the same as a float: the new weight is int(factor × 255)

// The rows of a joint matrix (Matrix, 16 floats): X, Y, Z, T
constexpr int kRowX = 0;
constexpr int kRowY = 4;
constexpr int kRowZ = 8;
constexpr int kRowT = 12;
constexpr int kRowSize = 4;

}  // namespace

AnimationTrackList AnimationTrackList::load(const LyN::Resource::Resource& resource) {
    resource.expectTag("TRL_");
    const u32 version = resource.version();
    if (version < kFirstVersionWithoutEventTracks)
        throw Gear::LoadError(Gear::format("track list version %u (event tracks) isn't read", version));

    LyN::Resource::Reader reader(resource.data());
    AnimationTrackList trackList;
    trackList.flags_ = reader.readU32();
    trackList.frameDelay_ = reader.readF32();

    if (trackList.flags_ & kFlagSignals) {
        // The signals (0x797730): u16 dummy_default (0xC0DE: a u32 version follows), u32 the list
        // count, then per list (0x7977E0) u32 m_id, u32 len and len signals (0x835A80): f32 m_time,
        // f32 m_length, u32 m_flags, u32 type, then type 0 u32 m_id (0x84BD70), else a sound
        // (0x84BDE0): u32 m_mdfRank, [u32 m_soundBank (version > 0x21)], u32 m_soundId, u32 m_channel
        if (reader.readU16() == kSignalBlockVersionMarker) reader.skip(kVersionBytes);
        const u32 numLists = reader.readU32();
        trackList.signalLists_.resize(numLists);
        for (SignalList& list : trackList.signalLists_) {
            list.id = reader.readU32();
            list.signals.resize(reader.readU32());
            for (Signal& signal : list.signals) {
                signal.time = reader.readF32();
                signal.length = reader.readF32();
                signal.flags = reader.readU32();
                signal.type = reader.readU32();
                signal.id = reader.readU32();
                if (signal.type != kSignalTypeId) {
                    if (version > kLastVersionWithoutSoundBank) signal.soundBank = reader.readU32();
                    signal.soundId = reader.readU32();
                    signal.channel = reader.readU32();
                }
            }
        }
    }

    const u32 animationSize = reader.readU32();
    const u8* animationBlob = reader.take(animationSize);
    if (animationSize) {
        trackList.animation_ =
            LyN::EdgeAnimation::Animation::parse(std::vector<u8>(animationBlob, animationBlob + animationSize));
        trackList.hasAnimation_ = true;
    }

    reader.skip(kIsEdgeAnimOrigBytes);  // isEdgeAnimOrig
    if (version >= kFirstVersionWithSpeed) trackList.speed_ = reader.readF32();
    if (reader.remaining()) throw Gear::LoadError(Gear::format("track list: %zu bytes left over", reader.remaining()));

    return trackList;
}

namespace {

// A command of the list: 2 evaluate a leaf, 3 blend the top two poses by a branch
struct Command {
    u16 op = 0;
    u16 index = 0;
};

// 0xC34E40: the branch's children, then the branch (post-order); a leaf is command 2 (5 when its
// flags have 0x6), and a leaf or branch with flag 0x1 is followed by a command 4
void build(u16 branchIndex, std::span<const Branch> branches, std::span<const Leaf> leaves, std::vector<Command>& out) {
    const Branch& branch = branches[branchIndex];
    for (u16 child : {branch.left, branch.right}) {
        if (child & kBranch) {
            build(child & ~kBranch, branches, leaves, out);
        } else if (child & kLeaf) {
            const u16 leaf = child & ~kLeaf;

            // A leaf with flags (stored poses, command 4) isn't implemented (OT-0580)
            out.push_back({kCommandEvaluateLeaf, leaf});
        }
    }

    // A branch with flag 1 (command 4) isn't implemented (OT-0580)
    out.push_back({kCommandBlend, branchIndex});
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
    const size_t numJoints = left.joints.size();

    // The weights are written over the left pose's own: each joint's is read before it is written, and a pose
    // without weights reads none
    std::vector<u8>& weights = left.weights;
    weights.resize(numJoints);
    for (size_t j = 0; j < numJoints; j++) {
        const u8 leftWeight = left.weighted ? left.weights[j] : kFullWeight;
        const u8 rightWeight = right.weighted ? right.weights[j] : kFullWeight;
        JointPose& leftJoint = left.joints[j];
        const JointPose& rightJoint = right.joints[j];

        if (leftWeight > 0 && rightWeight > 0) {
            const f32 leftFactor = f32(leftWeight) * kByteToUnit;
            const f32 rightFactor = f32(rightWeight) * kByteToUnit;
            const f32 larger = leftFactor < rightFactor ? rightFactor : leftFactor;  // maxps
            const f32 reciprocal = rcpEstimate(larger);
            const f32 refined = ((-larger * reciprocal) * reciprocal + reciprocal) + reciprocal;
            const f32 rightShare =
                (leftFactor < rightFactor ? ((leftFactor * alpha + rightFactor) - leftFactor) : rightFactor * alpha) *
                refined;
            const f32 leftShare = 1.0f - rightShare;

            leftJoint.rotation = slerp(leftJoint.rotation, rightJoint.rotation, rightShare);
            for (int i = 0; i < 3; i++) {
                leftJoint.translation[i] =
                    leftJoint.translation[i] * leftShare + rightJoint.translation[i] * rightShare;
                leftJoint.scale[i] = leftJoint.scale[i] * leftShare + rightJoint.scale[i] * rightShare;
            }

            leftJoint.translation[3] = leftJoint.scale[3] = 1.0f;
            const i32 newWeight = i32((rightShare * rightFactor + leftShare * leftFactor) * kFullWeightFloat);
            i32 clampedWeight = newWeight;
            if (newWeight < 0)
                clampedWeight = 0;
            else if (newWeight > kFullWeight)
                clampedWeight = kFullWeight;
            weights[j] = u8(clampedWeight);
        } else if (leftWeight > 0) {
            weights[j] = leftWeight;
        } else if (rightWeight > 0) {
            leftJoint = rightJoint;
            weights[j] = rightWeight;
        } else {
            leftJoint = JointPose{};
            weights[j] = 0;
        }
    }

    left.weighted = true;
}

// 0xC2E3A0's per-joint matrix: the rotation normalised (rsqrtps and a Newton step), rows X, Y, Z
// scaled, T the translation. The branch for a joint weighed between 0 and 0xFF multiplies the
// Newton term by the component first, (k · c) · r, where the others have (k · r) · c.
Matrix jointMatrix(const JointPose& joint, bool weighedBetween = false) {
    const Quat& rotation = joint.rotation;
    const f32 lengthSquared =
        (rotation.w * rotation.w + rotation.y * rotation.y) + (rotation.z * rotation.z + rotation.x * rotation.x);
    const f32 inverseLength = rsqrtEstimate(lengthSquared);

    auto unit = [&](f32 component) {
        const f32 newton = 0.5f - inverseLength * inverseLength * lengthSquared * 0.5f;
        return weighedBetween ? (newton * component) * inverseLength + component * inverseLength
                              : newton * inverseLength * component + inverseLength * component;
    };

    const f32 x = unit(rotation.x), y = unit(rotation.y), z = unit(rotation.z), w = unit(rotation.w);
    const f32 x2 = x + x, y2 = y + y, z2 = z + z;
    const f32 sx = joint.scale[0], sy = joint.scale[1], sz = joint.scale[2];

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
            joint.translation[0],
            joint.translation[1],
            joint.translation[2],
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
    const Quat& poseRotation = pose.rotation;
    Quat bindRotation = bind.rotation;
    f32 dot = ((bindRotation.x * poseRotation.x + bindRotation.y * poseRotation.y) + bindRotation.z * poseRotation.z) +
              bindRotation.w * poseRotation.w;

    if (dot < 0.0f) {
        dot = -dot;
        bindRotation = {-bindRotation.x, -bindRotation.y, -bindRotation.z, -bindRotation.w};
    }

    f32 bindCoefficient, poseCoefficient;
    if (kSlerpLinearDot <= dot) {
        bindCoefficient = 1.0f - t;
        poseCoefficient = t;
    } else {
        const f32 theta = std::acos(dot);
        const f32 inverseSine = 1.0f / std::sin(theta);
        bindCoefficient = std::sin((1.0f - t) * theta) * inverseSine;
        poseCoefficient = std::sin(theta * t) * inverseSine;
    }

    JointPose out;
    out.rotation = {poseRotation.x * poseCoefficient + bindRotation.x * bindCoefficient,
                    poseRotation.y * poseCoefficient + bindRotation.y * bindCoefficient,
                    poseRotation.z * poseCoefficient + bindRotation.z * bindCoefficient,
                    poseRotation.w * poseCoefficient + bindRotation.w * bindCoefficient};
    for (int i = 0; i < 3; i++) {
        out.translation[i] = bind.translation[i] + (pose.translation[i] - bind.translation[i]) * t;
        out.scale[i] = bind.scale[i] + (pose.scale[i] - bind.scale[i]) * t;
    }

    out.translation[3] = out.scale[3] = 1.0f;
    return out;
}

// Row i of l × P: (l[i].y·P.Y + l[i].x·P.X) + l[i].z·P.Z, plus P.T for the translation row
Matrix compose(const Matrix& local, const Matrix& parent) {
    Matrix result{};
    for (int i = 0; i < 4; i++)
        for (int c = 0; c < 4; c++) {
            f32 v = (local[kRowSize * i + 1] * parent[kRowY + c] + local[kRowSize * i] * parent[kRowX + c]) +
                    local[kRowSize * i + 2] * parent[kRowZ + c];
            if (i == 3) v = v + parent[kRowT + c];
            result[kRowSize * i + c] = v;
        }

    return result;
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
        commands.push_back({kCommandEvaluateLeaf, 0});

    // 0xC34750: the commands on a stack of poses
    for (const Command& command : commands) {
        if (command.op == kCommandEvaluateLeaf) {
            const Leaf& leaf = leaves[command.index];
            if (depth == stack.size()) stack.emplace_back();
            Pose& leafPose = stack[depth++];
            leafPose.weights.clear();
            leafPose.weighted = false;
            leaf.animation->evaluate(leaf.time, skeleton, leafPose.joints);
            if (leaf.animation->hasJointWeights()) {
                // The animation's weight bytes copied raw, one per joint of the skeleton (the pose is flagged)
                const std::span<const u8> bytes = leaf.animation->jointWeights();
                leafPose.weights.assign(leafPose.joints.size(), u8(kFullWeight));
                std::copy_n(bytes.begin(), std::min(bytes.size(), leafPose.weights.size()), leafPose.weights.begin());
                leafPose.weighted = true;
            }
        } else {
            const Branch& branch = branches[command.index];
            if (depth < 2) return;

            // A relative blend (operations 1..6) isn't implemented (OT-0580)
            blend(stack[depth - 2], stack[depth - 1], branch.alpha);
            depth--;
        }
    }

    if (depth == 0) return;

    // The top pose's joint matrices, joint by joint in bone order. With weights (the pose's flag
    // bits 0 or 1) a joint weighed 0xFF is the pose's, 0 the skeleton's bind pose, any other the
    // pose's towards the bind pose
    const Pose& top = stack[depth - 1];
    const std::vector<JointPose>& topJoints = top.joints;
    const u32 numJoints = skeleton.numJoints();

    local.resize(numJoints);
    owner.resize(numJoints);
    for (u32 j = 0; j < numJoints; j++) {
        const u8 weight = top.weighted ? top.weights[j] : kFullWeight;
        if (weight == kFullWeight)
            local[j] = jointMatrix(topJoints[j]);
        else if (weight == 0)
            local[j] = jointMatrix(skeleton.bindPose()[j]);
        else
            local[j] = jointMatrix(towardsBind(topJoints[j], skeleton.bindPose()[j], weight), true);

        const i32 parent = j < parents.size() ? parents[j] : -1;
        owner[j] = parent < 0 ? local[j] : compose(local[j], owner[size_t(parent)]);
    }
}

}  // namespace LyN::EdgeAnimation
