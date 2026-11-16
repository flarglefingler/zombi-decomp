#include "Actions/Tree/NodeBlend.h"

#include "Actions/Tree/Tree.h"
#include "Math/matrix_interp.h"

namespace LyN::Actions {

void NodeBlend::preUpdate() {
    // 0x7813C0 (then 0x7806F0, the node's speed +0xAC for the signals: not mirrored)
    for (Node* c : children) c->preUpdate();
}

f32 NodeBlend::totalPlayTime() {
    // 0x780B90, kept while kTotalDirty is clear: the new side's, or in step a mix of both
    if (flags & kTotalDirty) {
        if (!(blendFlags & kInStep)) {
            cachedTotal = children[0]->totalPlayTime();
        } else {
            f32 t0 = children[0]->totalPlayTime();
            if (t0 < 0.0f) t0 = -1.0f;
            f32 t1 = children[1]->totalPlayTime();
            if (t1 < 0.0f) t1 = -1.0f;
            if (t0 == -1.0f)
                cachedTotal = t1 < 0.0f ? -1.0f : t1;
            else
                cachedTotal = t0 < 0.0f ? t0 * r + (1.0f - r) * t1 : t0;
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
    const Gear::Mat4& a = children[0]->mb;
    const Gear::Mat4& b = children[1]->mb;
    const f32 u = 1.0f - r;

    mb = LyN::Math::matrixInterp(a, b, u);
    for (int k = 0; k < 4; k++) mb.m[12 + k] = u * (b.m[12 + k] - a.m[12 + k]) + a.m[12 + k];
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
    if ((blendFlags & kInStep) && !(blendFlags & (kOldFrozen | kNewFrozen))) return goForwardInStep(dt, goFlags);

    return goForwardApart(dt, goFlags);
}

f32 NodeBlend::goForwardApart(f32 dt, u32 goFlags) {
    // 0x781040: each side by dt, unless frozen; the new side's leftover goes back (the old one's
    // when the new one is frozen)
    f32 left = 0.0f;
    const bool newFrozen = (blendFlags & kNewFrozen) != 0;
    if (!newFrozen) {
        left = children[0]->goForward(dt, goFlags);
        ratio = children[0]->ratio;
    }

    if (!(blendFlags & kOldFrozen)) {
        const f32 l = children[1]->goForward(dt, goFlags);
        if (newFrozen) {
            ratio = children[1]->ratio;
            left = l;
        }
    }

    magicBoxCombine();
    return left;
}

f32 NodeBlend::goForwardInStep(f32 dt, u32 goFlags) {
    // 0x781180: both sides by the same ratio, from their total play times
    const f32 t0 = children[0]->totalPlayTime();
    const f32 d0 = t0 < 0.0f ? -1.0f : dt / t0;
    const f32 t1 = children[1]->totalPlayTime();
    const f32 d1 = t1 < 0.0f ? -1.0f : dt / t1;
    f32 d;

    if (d0 == -1.0f)
        d = d1 < 0.0f ? -1.0f : d1;
    else
        d = d0 < 0.0f ? d0 * r + (1.0f - r) * d1 : d0;
    f32 left = 0.0f;
    if (d != -1.0f) {
        left = children[0]->goForwardRatio(d, goFlags);
        ratio = children[0]->ratio;
        children[1]->goForwardRatio(d, goFlags);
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
    children[0]->goForwardRatio(dRatio, goFlags);
    ratio = children[0]->ratio;
    children[1]->goForwardRatio(dRatio, goFlags);
    magicBoxCombine();

    return 0.0f;
}

void NodeBlend::weightsVisit() {
    // 0x781520, then the children visit (0x7804D0)
    if (children.size() > 0) children[0]->weight = weight * r;
    if (children.size() > 1) children[1]->weight = (1.0f - r) * weight;
    Node::weightsVisit();
}

u16 NodeBlend::generateEdgeTree() {
    // 0x780920: the old side alone while r ≤ 0.0001, the new alone from 0.9999, else a branch
    // {op 0, α = 1 − r} with the new side left and the old right
    if (!(0.0001f < r)) return children[1]->generateEdgeTree();
    if (!(r < 1.0f - 0.0001f)) return children[0]->generateEdgeTree();
    const size_t b = tree->branches.size();
    tree->branches.push_back({0, 0, 0, 0, 1.0f - r});
    const u16 l = children[0]->generateEdgeTree();
    if (l == 0) return 0;
    const u16 rr = children[1]->generateEdgeTree();
    if (rr == 0) return 0;
    tree->branches[b].left = l;
    tree->branches[b].right = rr;

    return u16(b | LyN::EdgeAnimation::kBranch);
}

void NodeBlend::remove() {
    // 0x781460. The father's list is the only one changed (its second list, +0x3C, keeps the node:
    // ACT_TreeGet reads that one on action nodes, which a blend is never the father of).
    Node* next = children[0];
    childRemove(next);
    next->father = father;
    if (!father)
        tree->root = next;
    else
        father->children[size_t(father->childIndex(this))] = next;
    father = nullptr;
    tree->nodeDelete(this);
}

}  // namespace LyN::Actions
