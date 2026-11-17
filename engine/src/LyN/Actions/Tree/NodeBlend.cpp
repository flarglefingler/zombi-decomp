#include "Actions/Tree/NodeBlend.h"

#include <bit>
#include <cmath>

#include "Actions/Tree/Tree.h"
#include "Math/matrix_interp.h"
#include "Gear/Logging/Log.h"

// NodeBlend (source): the two nodes of an action tree that combine children (docs/formats/animation.md 3).
// NodeBlend is the run-time crossfade of a changing action: child 0 (the new side) takes over from child 1 (the old
// one) as its share r goes from 0 to 1, then the node removes itself. NodeMix blends any number of children by weight
// slots that follow tree variables; both give the children their share of the pose (the weight visitor), move them
// forward (apart, or in step by ratio), combine the magic box moves they made and build the edge tree's branches.
// Was: NodeBlend.cpp (NodeBlend) and NodeMix.cpp (NodeMix).

namespace LyN::Actions {

namespace {

// The blend node's two sides: child 0 is the new side, child 1 the old one (0x780350)
constexpr size_t kNewSide = 0;
constexpr size_t kOldSide = 1;

// A share or a weight at or below this counts as none, and one within it of 1 as the whole (0x780920, 0x77E9D0,
// 0x77DE00, 0x77F850)
constexpr f32 kShareEpsilon = 0.0001f;

// The node flag bit that goes up to the fathers with kTotalDirty (flag 0x2, 0x77A2C0): a mix sets it with the others
// when a weight slot changes (0x77FCE0)
constexpr u32 kChangedUpFlag = 2;

// The translation of a magic box matrix: the four floats of its last row (row-vector matrix, [12..15])
constexpr int kTranslationIndex = 12;

// The in-step ratio's wrap (0x77F850, 0x77F430): minus its truncation, one less below 0
f32 wrap(f32 value) {
    f32 whole = f32(i32(value));
    if (value < 0.0f) whole = whole - 1.0f;
    return value - whole;
}

}  // namespace

void NodeBlend::preUpdate() {
    // 0x7813C0 (then 0x7806F0, the node's speed +0xAC for the signals: not mirrored)
    for (Node* child : children) child->preUpdate();
}

f32 NodeBlend::totalPlayTime() {
    // 0x780B90, kept while kTotalDirty is clear: the new side's, or in step a mix of both
    if (flags & kTotalDirty) {
        if (!(blendFlags & kInStep)) {
            cachedTotal = children[kNewSide]->totalPlayTime();
        } else {
            f32 newTotal = children[kNewSide]->totalPlayTime();
            if (newTotal < 0.0f) newTotal = -1.0f;

            f32 oldTotal = children[kOldSide]->totalPlayTime();
            if (oldTotal < 0.0f) oldTotal = -1.0f;

            if (newTotal == -1.0f)
                cachedTotal = oldTotal < 0.0f ? -1.0f : oldTotal;
            else
                cachedTotal = newTotal < 0.0f ? newTotal * r + (1.0f - r) * oldTotal : newTotal;
        }
    }

    flags &= ~kTotalDirty;
    return cachedTotal;
}

void NodeBlend::advance() {
    r = tree->dt / duration + r;
    if (1.0f <= r) {
        r = 1.0f;
        tree->removalQueue(this);  // 0x6E7690
    }
}

void NodeBlend::magicBoxCombine() {
    // 0x780570: the new side's move (child 0) toward the old side's (child 1) by 1 − r, a single
    // translation lerp. A side that didn't go forward this frame gives its last one.
    const Gear::Mat4& newMove = children[kNewSide]->mb;
    const Gear::Mat4& oldMove = children[kOldSide]->mb;
    const f32 u = 1.0f - r;

    mb = LyN::Math::matrixInterp(newMove, oldMove, u);
    for (int k = 0; k < 4; k++) {
        mb.m[kTranslationIndex + k] = u * (oldMove.m[kTranslationIndex + k] - newMove.m[kTranslationIndex + k]) +
                                      newMove.m[kTranslationIndex + k];
    }
}

f32 NodeBlend::goForward(f32 dt, u32 goFlags) {
    // 0x780D70: the share moves by the tree's dt, then the weight visitor (0xC9DC70, the node's
    // vt+4) hands the moved shares down before the sides go forward, so the signals they cross
    // carry this frame's shares: a new action's first frame in a crossfade weighs dt / duration,
    // not 0 (a zombie's detection scream, a stop-on-out sound that begins on that frame, starts)
    mb = Gear::Mat4{};
    advance();
    if (dt != 0.0f) flagsSet(kAllDirty);
    weightsVisit();

    const bool inStep = (blendFlags & kInStep) != 0;
    const bool eitherFrozen = (blendFlags & (kOldFrozen | kNewFrozen)) != 0;
    if (inStep && !eitherFrozen) return goForwardInStep(dt, goFlags);

    return goForwardApart(dt, goFlags);
}

f32 NodeBlend::goForwardApart(f32 dt, u32 goFlags) {
    // 0x781040: each side by dt, unless frozen; the new side's leftover goes back (the old one's
    // when the new one is frozen)
    f32 left = 0.0f;
    const bool newFrozen = (blendFlags & kNewFrozen) != 0;
    if (!newFrozen) {
        left = children[kNewSide]->goForward(dt, goFlags);
        ratio = children[kNewSide]->ratio;
    }

    if (!(blendFlags & kOldFrozen)) {
        const f32 oldLeft = children[kOldSide]->goForward(dt, goFlags);
        if (newFrozen) {
            ratio = children[kOldSide]->ratio;
            left = oldLeft;
        }
    }

    magicBoxCombine();
    return left;
}

f32 NodeBlend::goForwardInStep(f32 dt, u32 goFlags) {
    // 0x781180: both sides by the same ratio, from their total play times
    const f32 newTotal = children[kNewSide]->totalPlayTime();
    const f32 newStep = newTotal < 0.0f ? -1.0f : dt / newTotal;
    const f32 oldTotal = children[kOldSide]->totalPlayTime();
    const f32 oldStep = oldTotal < 0.0f ? -1.0f : dt / oldTotal;

    f32 step;
    if (newStep == -1.0f)
        step = oldStep < 0.0f ? -1.0f : oldStep;
    else
        step = newStep < 0.0f ? newStep * r + (1.0f - r) * oldStep : newStep;

    f32 left = 0.0f;
    if (step != -1.0f) {
        left = children[kNewSide]->goForwardRatio(step, goFlags);
        ratio = children[kNewSide]->ratio;
        children[kOldSide]->goForwardRatio(step, goFlags);
    }

    magicBoxCombine();
    return totalPlayTime() * left;
}

f32 NodeBlend::goForwardRatio(f32 dRatio, u32 goFlags) {
    // 0x780EB0
    mb = Gear::Mat4{};
    if (frozenFor(goFlags)) return 0.0f;

    if (dRatio != 0.0f) flagsSet(kAllDirty);
    advance();
    children[kNewSide]->goForwardRatio(dRatio, goFlags);
    ratio = children[kNewSide]->ratio;
    children[kOldSide]->goForwardRatio(dRatio, goFlags);
    magicBoxCombine();

    return 0.0f;
}

void NodeBlend::weightsVisit() {
    // 0x781520, then the children visit (0x7804D0)
    if (children.size() > 0) children[kNewSide]->weight = weight * r;
    if (children.size() > 1) children[kOldSide]->weight = (1.0f - r) * weight;
    Node::weightsVisit();
}

u16 NodeBlend::generateEdgeTree() {
    // 0x780920: the old side alone while r ≤ 0.0001, the new alone from 0.9999, else a branch
    // {op 0, α = 1 − r} with the new side left and the old right
    if (!(kShareEpsilon < r)) return children[kOldSide]->generateEdgeTree();
    if (!(r < 1.0f - kShareEpsilon)) return children[kNewSide]->generateEdgeTree();

    const size_t branchIndex = tree->branches.size();
    tree->branches.push_back({0, 0, 0, 0, 1.0f - r});

    const u16 leftNode = children[kNewSide]->generateEdgeTree();
    if (leftNode == 0) return 0;

    const u16 rightNode = children[kOldSide]->generateEdgeTree();
    if (rightNode == 0) return 0;

    tree->branches[branchIndex].left = leftNode;
    tree->branches[branchIndex].right = rightNode;

    return u16(branchIndex | LyN::EdgeAnimation::kBranch);
}

void NodeBlend::remove() {
    // 0x781460. The father's list is the only one changed (its second list, +0x3C, keeps the node:
    // ACT_TreeGet reads that one on action nodes, which a blend is never the father of).
    Node* next = children[kNewSide];
    childRemove(next);
    next->father = father;
    if (!father)
        tree->root = next;
    else
        father->children[size_t(father->childIndex(this))] = next;

    father = nullptr;
    tree->nodeDelete(this);
}

void NodeMix::childAdd(Node* child) {
    // 0x77DD60
    const size_t before = children.size();
    Node::childAdd(child);
    if (children.size() != before && weights.size() < children.size()) weights.push_back(1.0f);
}

void NodeMix::childRemove(Node* child) {
    // 0x77FE90
    const int index = childIndex(child);
    Node::childRemove(child);
    if (index >= 0 && size_t(index) < weights.size()) weights.erase(weights.begin() + index);
}

void NodeMix::preUpdate() {
    // 0x77FCE0: the children first, then each binding copies its variable into its weight slot
    for (Node* child : children) child->preUpdate();

    for (const auto& [slot, key] : bindings) {
        const TreeData::Variable* variable = tree->variable(key);
        if (!variable || slot >= weights.size()) continue;

        const f32 value = std::bit_cast<f32>(variable->value[0]);
        if (value != weights[slot]) {
            weights[slot] = value;
            flagsSet(kWeightsDirty | kTotalDirty | kChangedUpFlag);
        }
    }

    // (0x77E0E0: the mix's speed, +0xE8, for the signals: not mirrored)
}

void NodeMix::weightTotals() {
    // 0x7801F0
    totalWeight_ = 0;
    timedWeight_ = 0;
    for (size_t i = 0; i < children.size() && i < weights.size(); i++) {
        f32 weightOfChild = weights[i];
        totalWeight_ = totalWeight_ + weightOfChild;
        if (children[i]->totalPlayTime() < 0.0f) weightOfChild = 0;
        timedWeight_ = timedWeight_ + weightOfChild;
    }

    flags &= ~kWeightsDirty;
}

f32 NodeMix::totalWeight() {
    if (flags & kWeightsDirty) weightTotals();
    return totalWeight_;
}

f32 NodeMix::timedWeight() {
    if (flags & kWeightsDirty) weightTotals();
    return timedWeight_;
}

f32 NodeMix::totalPlayTime() {
    // 0x77EF80, kept while kTotalDirty is clear (DAT_00D33C20 is 1). Mode 0: the children's times
    // by their share of the timed weight.
    if (flags & kTotalDirty) {
        const f32 timed = timedWeight();
        if (timed == 0.0f) {
            cachedTotal = -1.0f;
            flags &= ~kTotalDirty;
            return cachedTotal;
        }

        if (mode == kModeInStep) {
            cachedTotal = 0;
            for (size_t i = 0; i < children.size() && i < weights.size(); i++) {
                const f32 childTotal = children[i]->totalPlayTime();
                cachedTotal = cachedTotal + (childTotal < 0.0f ? 0.0f : (weights[i] / timed) * childTotal);
            }
        } else {
            // Mode 1 (by the lead, 0x77F600) isn't implemented (OT-0581)
            cachedTotal = -1.0f;
        }
    }

    flags &= ~kTotalDirty;
    return cachedTotal;
}

void NodeMix::magicBoxCombine() {
    // 0x77DE00: the weighted children's moves averaged in turn, each by its weight slot over the
    // total of all the slots. The translation is lerped twice (0xBB8290 lerps it, then again from
    // that result): a child's effective share is 1 − (1 − t)² (known-bugs.md #31).
    f32 total = 0.0f;
    for (size_t i = 0; i < children.size() && i < weights.size(); i++) total = total + weights[i];

    f32 accumulated = 0.0f;
    for (size_t i = 0; i < children.size() && i < weights.size(); i++) {
        if (!(kShareEpsilon < weights[i])) continue;

        const f32 childShare = weights[i] / total;
        accumulated = accumulated + childShare;

        const f32 t = childShare / accumulated;
        const Gear::Mat4& childMove = children[i]->mb;
        mb = LyN::Math::matrixInterp(mb, childMove, t);
        for (int k = 0; k < 4; k++) {
            mb.m[kTranslationIndex + k] =
                t * (childMove.m[kTranslationIndex + k] - mb.m[kTranslationIndex + k]) + mb.m[kTranslationIndex + k];
        }
    }
}

f32 NodeMix::goForward(f32 dt, u32 goFlags) {
    // 0x77F220 (the magic box's move starts as the identity; every path that moves the children
    // combines theirs)
    mb = Gear::Mat4{};
    if (frozenFor(goFlags)) return 0.0f;

    flagsSet(kWeightsDirty);
    if (mode == kModeInStep || mode == kModeByLead) {
        if (timedWeight() == 0.0f) return 0.0f;
        if (mode == kModeInStep) return goForwardInStep(dt, goFlags);

        // Mode 1 (by the lead, 0x77F600) isn't implemented (OT-0581)
        return 0.0f;
    }

    // Other modes: every weighted child by dt
    f32 left = 0.0f;
    for (size_t i = 0; i < children.size() && i < weights.size(); i++) {
        if (kShareEpsilon < weights[i]) {
            const f32 childLeft = children[i]->goForward(dt, goFlags);
            left = 0.0f <= left - childLeft ? left : childLeft;
        }
    }

    magicBoxCombine();
    ratio = -1.0f;

    return left;
}

f32 NodeMix::goForwardInStep(f32 dt, u32 goFlags) {
    // 0x77F850: the ratio advances by dt over the weight-averaged duration; each weighted child is
    // put back on the mix's ratio first when they differ by more than 0.0001
    const f32 dRatio = totalPlayTime() <= 0.0f ? 0.0f : dt / totalPlayTime();
    f32 left = 0.0f;
    for (size_t i = 0; i < children.size() && i < weights.size(); i++) {
        if (!(kShareEpsilon < weights[i])) continue;

        Node* child = children[i];
        if (kShareEpsilon < std::fabs(child->ratio - ratio)) child->setRatio(ratio);

        const f32 childLeft = child->goForwardRatio(dRatio, goFlags);
        left = 0.0f <= left - childLeft ? left : childLeft;
    }

    magicBoxCombine();
    ratio = wrap(ratio + dRatio);

    return totalPlayTime() * left;
}

f32 NodeMix::goForwardRatio(f32 dRatio, u32 goFlags) {
    // 0x77F430
    mb = Gear::Mat4{};
    if (frozenFor(goFlags)) return 0.0f;

    f32 left = 0.0f;
    for (size_t i = 0; i < children.size() && i < weights.size(); i++) {
        if (kShareEpsilon < weights[i]) {
            const f32 childLeft = children[i]->goForwardRatio(dRatio, goFlags);
            left = 0.0f <= left - childLeft ? left : childLeft;
        }
    }

    magicBoxCombine();
    ratio = wrap(ratio + dRatio);

    return left;
}

void NodeMix::weightsVisit() {
    // 0x7800F0 (the total from 0x77F1E0), then the children visit (0x77DCC0)
    const f32 total = totalWeight();
    for (size_t i = 0; i < children.size(); i++) {
        // (the nested ternary stays: an if chain or a named slot weight compiles to other instructions)
        children[i]->weight = total <= 0.0f ? 0.0f : (weight * (i < weights.size() ? weights[i] : 0.0f)) / total;
    }

    Node::weightsVisit();
}

u16 NodeMix::generateEdgeTree() {
    // 0x77E810: the children with a weight above 0, split in halves
    if (children.empty()) return 0;
    if (!(kShareEpsilon <= totalWeight())) return 0;

    std::vector<u32> live;
    for (u32 i = 0; i < weights.size(); i++)
        if (0.0f < weights[i]) live.push_back(i);

    return generate(0, u32(live.size()), live, 1.0f);
}

u16 NodeMix::generate(u32 first, u32 count, const std::vector<u32>& live, f32 share) {
    // 0x77E9D0: w_R = the right half's weight over the total; a branch {op 0, α = w_R / share}
    // over the halves, or one half alone when w_R is at most 0.0001 or at least 0.9999
    if (count == 1) return live[first] < children.size() ? children[live[first]]->generateEdgeTree() : 0;

    const u32 half = count >> 1;
    f32 right = 0.0f;
    for (u32 i = first + half; i < first + count; i++) right = right + weights[live[i]];
    right = right / totalWeight();

    if (!(kShareEpsilon < right)) return generate(first, half, live, share - right);
    if (!(right < 1.0f - kShareEpsilon)) return generate(first + half, count - half, live, right);

    const size_t branchIndex = tree->branches.size();
    tree->branches.push_back({0, 0, 0, 0, right / share});

    const u16 leftNode = generate(first, half, live, share - right);
    if (leftNode == 0) return 0;

    const u16 rightNode = generate(first + half, count - half, live, right);
    if (rightNode == 0) return 0;

    tree->branches[branchIndex].left = leftNode;
    tree->branches[branchIndex].right = rightNode;

    return u16(branchIndex | LyN::EdgeAnimation::kBranch);
}

}  // namespace LyN::Actions
