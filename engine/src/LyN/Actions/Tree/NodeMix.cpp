#include "Actions/Tree/NodeMix.h"

#include <bit>
#include <cmath>

#include "Actions/Tree/Tree.h"
#include "Gear/Logging/Log.h"
#include "Math/matrix_interp.h"

namespace LyN::Actions {

namespace {

// The in-step ratio's wrap (0x77F850, 0x77F430): minus its truncation, one less below 0
f32 wrap(f32 r) {
    f32 whole = f32(i32(r));
    if (r < 0.0f) whole = whole - 1.0f;
    return r - whole;
}

void warnMode(i32 mode) {
    static bool warned = false;
    if (!warned) LOG_WARN("ACT: mix mode %d (by the lead, 0x77F600) isn't implemented", mode);
    warned = true;
}

}  // namespace

void NodeMix::childAdd(Node* child) {
    // 0x77DD60
    const size_t before = children.size();
    Node::childAdd(child);
    if (children.size() != before && weights.size() < children.size()) weights.push_back(1.0f);
}

void NodeMix::childRemove(Node* child) {
    // 0x77FE90
    const int i = childIndex(child);
    Node::childRemove(child);
    if (i >= 0 && size_t(i) < weights.size()) weights.erase(weights.begin() + i);
}

void NodeMix::preUpdate() {
    // 0x77FCE0: the children first, then each binding copies its variable into its weight slot
    for (Node* c : children) c->preUpdate();
    for (const auto& [slot, key] : bindings) {
        const TreeData::Variable* v = tree->variable(key);
        if (!v || slot >= weights.size()) continue;
        const f32 value = std::bit_cast<f32>(v->value[0]);
        if (value != weights[slot]) {
            weights[slot] = value;
            flagsSet(kWeightsDirty | kTotalDirty | 2);
        }
    }
    // (0x77E0E0: the mix's speed, +0xE8, for the signals: not mirrored)
}

void NodeMix::weightTotals() {
    // 0x7801F0
    totalWeight_ = 0;
    timedWeight_ = 0;
    for (size_t i = 0; i < children.size() && i < weights.size(); i++) {
        f32 w = weights[i];
        totalWeight_ = totalWeight_ + w;
        if (children[i]->totalPlayTime() < 0.0f) w = 0;
        timedWeight_ = timedWeight_ + w;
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

        if (mode == 0) {
            cachedTotal = 0;
            for (size_t i = 0; i < children.size() && i < weights.size(); i++) {
                const f32 t = children[i]->totalPlayTime();
                cachedTotal = cachedTotal + (t < 0.0f ? 0.0f : (weights[i] / timed) * t);
            }
        } else {
            if (mode == 1) warnMode(mode);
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
    f32 acc = 0.0f;
    for (size_t i = 0; i < children.size() && i < weights.size(); i++) {
        if (!(0.0001f < weights[i])) continue;
        const f32 f = weights[i] / total;
        acc = acc + f;
        const f32 t = f / acc;
        const Gear::Mat4& c = children[i]->mb;
        mb = LyN::Math::matrixInterp(mb, c, t);
        for (int k = 0; k < 4; k++) mb.m[12 + k] = t * (c.m[12 + k] - mb.m[12 + k]) + mb.m[12 + k];
    }
}

f32 NodeMix::goForward(f32 dt, u32 goFlags) {
    // 0x77F220 (the magic box's move starts as the identity; every path that moves the children
    // combines theirs)
    mb = Gear::Mat4{};
    if (frozenFor(goFlags)) return 0.0f;
    flagsSet(kWeightsDirty);
    if (mode == 0 || mode == 1) {
        if (timedWeight() == 0.0f) return 0.0f;
        if (mode == 0) return goForwardInStep(dt, goFlags);
        warnMode(mode);
        return 0.0f;
    }

    // Other modes: every weighted child by dt
    f32 left = 0.0f;
    for (size_t i = 0; i < children.size() && i < weights.size(); i++)
        if (0.0001f < weights[i]) {
            const f32 l = children[i]->goForward(dt, goFlags);
            left = 0.0f <= left - l ? left : l;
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
        if (!(0.0001f < weights[i])) continue;
        Node* c = children[i];
        if (0.0001f < std::fabs(c->ratio - ratio)) c->setRatio(ratio);
        const f32 l = c->goForwardRatio(dRatio, goFlags);
        left = 0.0f <= left - l ? left : l;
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
    for (size_t i = 0; i < children.size() && i < weights.size(); i++)
        if (0.0001f < weights[i]) {
            const f32 l = children[i]->goForwardRatio(dRatio, goFlags);
            left = 0.0f <= left - l ? left : l;
        }
    magicBoxCombine();
    ratio = wrap(ratio + dRatio);

    return left;
}

void NodeMix::weightsVisit() {
    // 0x7800F0 (the total from 0x77F1E0), then the children visit (0x77DCC0)
    const f32 total = totalWeight();
    for (size_t i = 0; i < children.size(); i++)
        children[i]->weight = total <= 0.0f ? 0.0f : (weight * (i < weights.size() ? weights[i] : 0.0f)) / total;
    Node::weightsVisit();
}

u16 NodeMix::generateEdgeTree() {
    // 0x77E810: the children with a weight above 0, split in halves
    if (children.empty()) return 0;
    if (!(0.0001f <= totalWeight())) return 0;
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
    if (!(0.0001f < right)) return generate(first, half, live, share - right);
    if (!(right < 1.0f - 0.0001f)) return generate(first + half, count - half, live, right);
    const size_t b = tree->branches.size();
    tree->branches.push_back({0, 0, 0, 0, right / share});
    const u16 l = generate(first, half, live, share - right);
    if (l == 0) return 0;
    const u16 r = generate(first + half, count - half, live, right);
    if (r == 0) return 0;
    tree->branches[b].left = l;
    tree->branches[b].right = r;

    return u16(b | LyN::EdgeAnimation::kBranch);
}

}  // namespace LyN::Actions
