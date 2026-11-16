#include "edge_weights_check.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "EdgeAnimation/track_list.h"
#include "EdgeAnimation/Blend.h"
#include "Resource/ResourceContainer.h"
#include "Skeleton/Skeleton.h"

// The per-joint weights of the first-person take-in animations (docs/formats/census.md 3): the two
// animations that carry them (MC1_FGH_W01_STD_Select_In AF000D40, MC1_FGH_W02_STD_Select_In 1A200E97)
// through the animation job. The expected matrices are computed here in double precision from the
// rules of 0xC2E3A0 (a joint weighed 0 is the skeleton's bind pose, 0xFF the pose's, any other the pose
// towards the bind pose by weight / 255) and of 0xC35410 (the blend's alpha rescaled by the two poses'
// weights).
namespace Host::Tools {

namespace {

int failures = 0;

void expect(bool ok, const char* what) {
    std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) failures++;
}

using Matrix = LyN::EdgeAnimation::Matrix;

struct Pose {
    double q[4], t[3], s[3];
};

Pose pose(const LyN::EdgeAnimation::JointPose& j) {
    return {{j.rotation.x, j.rotation.y, j.rotation.z, j.rotation.w},
            {j.translation[0], j.translation[1], j.translation[2]},
            {j.scale[0], j.scale[1], j.scale[2]}};
}

// 0xC2E3A0's matrix: rows X, Y, Z (scaled) from the normalised quaternion, T the translation
Matrix matrixOf(const Pose& p) {
    const double n = std::sqrt(p.q[0] * p.q[0] + p.q[1] * p.q[1] + p.q[2] * p.q[2] + p.q[3] * p.q[3]);
    const double x = p.q[0] / n, y = p.q[1] / n, z = p.q[2] / n, w = p.q[3] / n;
    const double m[16] = {p.s[0] * (1 - 2 * (y * y + z * z)),
                          p.s[0] * 2 * (x * y + z * w),
                          p.s[0] * 2 * (x * z - y * w),
                          0,
                          p.s[1] * 2 * (x * y - z * w),
                          p.s[1] * (1 - 2 * (x * x + z * z)),
                          p.s[1] * 2 * (y * z + x * w),
                          0,
                          p.s[2] * 2 * (x * z + y * w),
                          p.s[2] * 2 * (y * z - x * w),
                          p.s[2] * (1 - 2 * (x * x + y * y)),
                          0,
                          p.t[0],
                          p.t[1],
                          p.t[2],
                          1};
    Matrix out;

    for (int i = 0; i < 16; i++) out[i] = float(m[i]);
    return out;
}

// The pose towards the bind pose: the bind pose's coefficient first (0xC2E3A0's branch)
Pose towards(const Pose& pose, const Pose& bind, double t) {
    double b[4] = {bind.q[0], bind.q[1], bind.q[2], bind.q[3]};
    double d = b[0] * pose.q[0] + b[1] * pose.q[1] + b[2] * pose.q[2] + b[3] * pose.q[3];
    if (d < 0) {
        d = -d;
        for (double& v : b) v = -v;
    }

    double cb = 1 - t, cp = t;
    if (d < 0.999) {
        const double theta = std::acos(d);
        cb = std::sin((1 - t) * theta) / std::sin(theta);
        cp = std::sin(t * theta) / std::sin(theta);
    }

    Pose out;
    for (int i = 0; i < 4; i++) out.q[i] = pose.q[i] * cp + b[i] * cb;
    for (int i = 0; i < 3; i++) {
        out.t[i] = bind.t[i] + (pose.t[i] - bind.t[i]) * t;
        out.s[i] = bind.s[i] + (pose.s[i] - bind.s[i]) * t;
    }

    return out;
}

double distance(const Matrix& a, const Matrix& b) {
    double worst = 0;
    for (int i = 0; i < 16; i++) worst = std::max(worst, std::fabs(double(a[i]) - double(b[i])));
    return worst;
}

}  // namespace

int edgeWeightsCheck(const LyN::BigFile::Library& lib) {
    auto load = [&](u32 key) {
        auto bytes = lib.read(key);
        if (!bytes) {
            std::printf("FAIL  %08X: not in the archives\n", key);
            failures++;
            return LyN::EdgeAnimation::AnimationTrackList();
        }

        return LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes)));
    };

    auto bytes = lib.read(0x05D190B2);  // H_M_reg_Skelet.skn
    if (!bytes) {
        std::printf("FAIL  the skeleton isn't in the archives\n");
        return 1;
    }

    const LyN::Skeleton::Skeleton skeleton = LyN::Skeleton::Skeleton::load(LyN::Resource::Resource(std::move(*bytes)));
    const LyN::EdgeAnimation::Skeleton& edgeSkeleton = *skeleton.edge();
    const LyN::EdgeAnimation::AnimationTrackList weighted =
        load(0xAF000D40);   // MC1_FGH_W01_STD_Select_In: weights 0, 51, 153, 204, 255
    const LyN::EdgeAnimation::AnimationTrackList plain =
        load(0x0A1043C9);      // MC1_FGH_W02_STD_Select_In_Remigton770: none
    const std::span<const u8> weights = weighted.animation().jointWeights();

    expect(weighted.animation().hasJointWeights() && !plain.animation().hasJointWeights(),
           "AF000D40 has per-joint weights, 0A1043C9 (the same family) none");
    const u32 joints = edgeSkeleton.numJoints();
    expect(weights.size() >= joints, "the weights cover the skeleton's joints");

    size_t zero = 0, partial = 0, full = 0;
    for (u32 j = 0; j < joints; j++) (weights[j] == 0 ? zero : weights[j] == 255 ? full : partial)++;
    std::printf("      %u joints: %zu weighed 0, %zu between, %zu weighed 0xFF\n", joints, zero, partial, full);
    expect(zero > 0 && partial > 0 && full > 0, "all three kinds of joint are present");

    const f32 time = 0.3f;
    std::vector<LyN::EdgeAnimation::JointPose> raw;
    weighted.animation().evaluate(time, edgeSkeleton, raw);

    // 1. The weighted animation alone
    {
        const LyN::EdgeAnimation::Leaf leaf{&weighted.animation(), weighted.animation().headerSize(), 0, time};
        std::vector<LyN::EdgeAnimation::Matrix> local, owner;
        LyN::EdgeAnimation::evaluate({}, std::span<const LyN::EdgeAnimation::Leaf>(&leaf, 1), edgeSkeleton,
                                     skeleton.parents(), local, owner);
        double worstZero = 0, worstFull = 0, worstPartial = 0;
        for (u32 j = 0; j < joints; j++) {
            const Pose bind = pose(edgeSkeleton.bindPose()[j]), p = pose(raw[j]);
            if (weights[j] == 0)
                worstZero = std::max(worstZero, distance(local[j], matrixOf(bind)));
            else if (weights[j] == 255)
                worstFull = std::max(worstFull, distance(local[j], matrixOf(p)));
            else
                worstPartial =
                    std::max(worstPartial, distance(local[j], matrixOf(towards(p, bind, weights[j] / 255.0))));
        }

        std::printf("      alone: largest matrix difference %.2g (weight 0), %.2g (0xFF), %.2g (between)\n", worstZero,
                    worstFull, worstPartial);
        expect(worstZero < 1e-5, "alone: a joint weighed 0 is the skeleton's bind pose");
        expect(worstFull < 1e-5, "alone: a joint weighed 0xFF is the animation's pose");
        expect(worstPartial < 2e-4, "alone: a joint weighed between is the pose towards the bind pose by weight / 255");
    }

    // 2. Blended with an animation without weights (the left, 0xFF everywhere) by alpha 0.5
    {
        const f32 alpha = 0.5f;
        const LyN::EdgeAnimation::Leaf leaves[2] = {
            {&plain.animation(), plain.animation().headerSize(), 0, time},
            {&weighted.animation(), weighted.animation().headerSize(), 0, time}};
        const LyN::EdgeAnimation::Branch branch{0, u16(LyN::EdgeAnimation::kLeaf | 0),
                                                u16(LyN::EdgeAnimation::kLeaf | 1), 0, alpha};
        std::vector<LyN::EdgeAnimation::Matrix> blended, owner, left;

        LyN::EdgeAnimation::evaluate(std::span<const LyN::EdgeAnimation::Branch>(&branch, 1), leaves, edgeSkeleton,
                                     skeleton.parents(), blended, owner);
        LyN::EdgeAnimation::evaluate({}, std::span<const LyN::EdgeAnimation::Leaf>(leaves, 1), edgeSkeleton,
                                     skeleton.parents(), left, owner);
        std::vector<LyN::EdgeAnimation::JointPose> a;
        plain.animation().evaluate(time, edgeSkeleton, a);
        double worstLeft = 0, worstBlend = 0;
        size_t leftOnly = 0, blends = 0, towardsBind = 0;
        for (u32 j = 0; j < joints; j++) {
            if (weights[j] == 0) {
                // Weighed 0 on the right: the left joint, its weight 0xFF
                worstLeft = std::max(worstLeft, distance(blended[j], left[j]));
                leftOnly++;
                continue;
            }

            // Both weigh: alpha' = (fB * alpha) / max(1, fB) = fB * alpha (fB <= 1), the new weight
            // int((alpha' * fB + (1 - alpha') * 1) * 255) (0xFF unless fB is less than 1 and alpha > 0)
            const double fB = weights[j] / 255.0, ap = fB * alpha;
            const double fw = (ap * fB + (1 - ap)) * 255.0;
            const int w = int(fw > 255 ? 255 : fw);
            const Pose pa = pose(a[j]), pb = pose(raw[j]);

            // The blended joint (the slerp is Edge's: the engine's own function), then towards the bind pose
            const LyN::EdgeAnimation::Quat q =
                LyN::EdgeAnimation::slerp({float(pa.q[0]), float(pa.q[1]), float(pa.q[2]), float(pa.q[3])},
                                          {float(pb.q[0]), float(pb.q[1]), float(pb.q[2]), float(pb.q[3])}, float(ap));
            Pose p;

            p.q[0] = q.x, p.q[1] = q.y, p.q[2] = q.z, p.q[3] = q.w;
            for (int i = 0; i < 3; i++) {
                p.t[i] = pa.t[i] * (1 - ap) + pb.t[i] * ap;
                p.s[i] = pa.s[i] * (1 - ap) + pb.s[i] * ap;
            }

            if (w != 255) {
                p = towards(p, pose(edgeSkeleton.bindPose()[j]), w / 255.0);
                towardsBind++;
            }

            worstBlend = std::max(worstBlend, distance(blended[j], matrixOf(p)));
            blends++;
        }

        std::printf(
            "      blended with an unweighted animation: %zu left only, %zu blends (%zu then towards the bind pose); "
            "largest difference %.2g, %.2g\n",
            leftOnly, blends, towardsBind, worstLeft, worstBlend);
        expect(worstLeft < 1e-6, "blend: a joint the right weighs 0 on is the left's, exactly");
        expect(worstBlend < 5e-4, "blend: alpha rescaled by the weights, the new weight applied towards the bind pose");
        expect(towardsBind > 0, "blend: some joints end with a weight below 0xFF (partial weights survive a blend)");
    }

    return failures ? 1 : 0;
}

}  // namespace Host::Tools
