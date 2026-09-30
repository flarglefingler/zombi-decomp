#include "edge/blend.h"

#include <bit>

#include "core/log.h"
#include "edge/quaternion.h"

namespace edge {

namespace {

// A command of the list: 2 evaluate a leaf, 3 blend the top two poses by a branch
struct Command {
    u16 op = 0;
    u16 index = 0;
};

void warnOnce(bool& warned, const char* what) {
    if (!warned) LOG_WARN("edgeAnim: %s isn't implemented", what);
    warned = true;
}

// 0xC34E40: the branch's children, then the branch (post-order); a leaf is command 2 (5 when its
// flags have 0x6), and a leaf or branch with flag 0x1 is followed by a command 4
void build(u16 branch, std::span<const Branch> branches, std::span<const Leaf> leaves, std::vector<Command>& out) {
    static bool warned = false;
    const Branch& br = branches[branch];
    for (u16 child : {br.left, br.right}) {
        if (child & kBranch) {
            build(child & ~kBranch, branches, leaves, out);
        } else if (child & kLeaf) {
            const u16 leaf = child & ~kLeaf;
            if (leaves[leaf].flags & 7) warnOnce(warned, "a leaf with flags (stored poses, command 4)");
            out.push_back({2, leaf});
        }
    }
    if (br.flags & 1) warnOnce(warned, "a branch with flag 1 (command 4)");
    out.push_back({3, branch});
}

// 0xC35410, operation 0, for poses without per-joint weights (both weigh 0xFF / 255): α is
// rescaled by the larger weight (rcpps and a Newton step: 1 with exact reciprocals), then per
// joint the rotations are slerped from left to right and the translations and scales lerped.
void blendLinear(std::vector<JointPose>& left, const std::vector<JointPose>& right, f32 alpha) {
    const f32 wA = 255.0f * std::bit_cast<f32>(0x3B808081u), wB = wA;  // 0xC6A7B0: 1/255
    const f32 m = wA < wB ? wB : wA;  // maxps
    const f32 k = rcpEstimate(m);
    const f32 kk = ((-m * k) * k + k) + k;
    const f32 a = (wA < wB ? ((wA * alpha + wB) - wA) : wB * alpha) * kk;
    const f32 b = 1.0f - a;
    for (size_t j = 0; j < left.size(); j++) {
        JointPose& l = left[j];
        const JointPose& r = right[j];
        l.rotation = slerp(l.rotation, r.rotation, a);
        for (int i = 0; i < 3; i++) {
            l.translation[i] = l.translation[i] * b + r.translation[i] * a;
            l.scale[i] = l.scale[i] * b + r.scale[i] * a;
        }
        l.translation[3] = l.scale[3] = 1.0f;
    }
}

// 0xC2E3A0's per-joint matrix: the rotation normalised (rsqrtps and a Newton step), rows X, Y, Z
// scaled, T the translation
Matrix jointMatrix(const JointPose& p) {
    const Quat& q = p.rotation;
    const f32 len = (q.w * q.w + q.y * q.y) + (q.z * q.z + q.x * q.x);
    const f32 r = rsqrtEstimate(len);
    auto unit = [&](f32 c) { return (0.5f - r * r * len * 0.5f) * r * c + r * c; };
    const f32 x = unit(q.x), y = unit(q.y), z = unit(q.z), w = unit(q.w);
    const f32 x2 = x + x, y2 = y + y, z2 = z + z;
    const f32 sx = p.scale[0], sy = p.scale[1], sz = p.scale[2];
    return {sx * ((1.0f - z2 * z) - y2 * y), sx * (x * y2 + z2 * w), sx * (z * x2 - y2 * w), sx * 0.0f,
            sy * (x * y2 - z2 * w), sy * ((1.0f - x2 * x) - z2 * z), sy * (y * z2 + x2 * w), sy * 0.0f,
            sz * (z * x2 + y2 * w), sz * (y * z2 - x2 * w), sz * ((1.0f - y2 * y) - x2 * x), sz * 0.0f,
            p.translation[0], p.translation[1], p.translation[2], 1.0f};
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
    static bool warnedOp = false;
    // 0xC34F70: the root is branch 0, or leaf 0 when there are no branches
    std::vector<Command> commands;
    if (!branches.empty())
        build(0, branches, leaves, commands);
    else if (!leaves.empty())
        commands.push_back({2, 0});
    // 0xC34750: the commands on a stack of poses
    std::vector<std::vector<JointPose>> stack;
    for (const Command& c : commands) {
        if (c.op == 2) {
            const Leaf& leaf = leaves[c.index];
            stack.emplace_back();
            leaf.animation->evaluate(leaf.time, skeleton, stack.back());
        } else {
            const Branch& br = branches[c.index];
            if (stack.size() < 2) return;
            if (br.operation != 0) warnOnce(warnedOp, "a relative blend (operations 1..6)");
            blendLinear(stack[stack.size() - 2], stack.back(), br.alpha);
            stack.pop_back();
        }
    }
    if (stack.empty()) return;
    // The top pose's joint matrices, joint by joint in bone order
    const std::vector<JointPose>& pose = stack.back();
    const u32 numJoints = skeleton.numJoints();
    local.resize(numJoints);
    owner.resize(numJoints);
    for (u32 j = 0; j < numJoints; j++) {
        local[j] = jointMatrix(pose[j]);
        const i32 parent = j < parents.size() ? parents[j] : -1;
        owner[j] = parent < 0 ? local[j] : compose(local[j], owner[size_t(parent)]);
    }
}

}  // namespace edge
