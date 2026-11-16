#include "Actions/Tree/NodeItem.h"

#include "Actions/MagicBox.h"
#include "Actions/Tree/NodeAnim.h"

namespace LyN::Actions {

NodeItem::NodeItem(Tree* parentTree) : Node(parentTree, kItem) {
    // 0x77C590: the item's tree plays the same actions (+0x90) on the same skeleton, into the same
    // crossed signals (+0x12C = its tree's +0x84)
    if (parentTree) {
        itemTree.table = parentTree->table;
        itemTree.signals = parentTree->signals;
        itemTree.skeleton = parentTree->skeleton;
    }
}

void NodeItem::weightsVisit() {
    // 0x77D530
    if (!itemTree.root) return;
    itemTree.root->weight = weight;
    itemTree.root->weightsVisit();
}

void NodeItem::actionVisit(u16 action) {
    if (itemTree.root) itemTree.root->actionVisit(action);
}

void NodeItem::itemSet(const LyN::Actions::Item* it) {
    // 0x77D330
    item = it;
    if (!item) return;
    if (!item->tree) {
        if (item->trlKey) {
            // An anim node as the item's tree's root, over the item's span (0x8368F0)
            auto* anim = static_cast<NodeAnim*>(itemTree.nodeMake(kAnim));
            itemTree.root = anim;
            const LyN::Actions::Item::Range span = item->range();
            anim->trackListSet(item->trl, span.start, span.end);
        }
    } else {
        itemTree.copyFrom(*item->tree);
        if (tree) itemTree.table = tree->table;
    }

    if (itemTree.root) itemTree.root->reset();  // 0x6E90E0
}

void NodeItem::reset() {
    // 0x77D300
    repeatCount = 0;
    if (itemTree.root) itemTree.root->reset();
}

void NodeItem::preUpdate() {
    if (itemTree.root) itemTree.root->preUpdate();
}

f32 NodeItem::time() const {
    // 0x77CC40
    if (!itemTree.root) return -1.0f;
    const f32 t = itemTree.root->time();
    return t == -1.0f ? -1.0f : t / speedFactor();
}

f32 NodeItem::totalPlayTime() {
    // 0x77CCF0, kept while kTotalDirty is clear: the tree's over the play-speed factor
    if (flags & kTotalDirty) {
        cachedTotal = -1.0f;
        if (flags & kFrozen) {
            flags &= ~kTotalDirty;
            return cachedTotal;
        }

        if (itemTree.root) {
            cachedTotal = itemTree.root->totalPlayTime();
            if (cachedTotal != -1.0f) cachedTotal = cachedTotal / speedFactor();
        }
    }

    flags &= ~kTotalDirty;
    return cachedTotal;
}

void NodeItem::setRatio(f32 r) {
    // 0x77D480: its own clamped, the tree's root given the value as is
    ratio = r - 0.0f < 0.0f ? 0.0f : (1.0f - r < 0.0f ? 1.0f : r);
    if (itemTree.root) itemTree.root->setRatio(r);
}

f32 NodeItem::goForward(f32 dt, u32 goFlags) {
    // 0x77CE10: the tree forward by dt × the play-speed factor; what's left past its end counts a
    // repeat and starts it again, until the item's repeats are done; the rest goes back (over the
    // factor, dropped below 0.0001). The magic box: each advance of the tree composed in.
    mb = Gear::Mat4{};
    if (frozenFor(goFlags)) return 0.0f;
    treeDt = tree ? tree->dt : 0.0f;
    Node* root = itemTree.root;
    if (!root) return 0.0f;
    const f32 k = speedFactor();
    f32 d = dt * k;
    while (d != 0.0f && item) {
        d = root->goForward(d, goFlags);
        magicBoxCompose(mb, root->mb);
        if (d == 0.0f) break;
        repeatCount = u8(repeatCount + 1);
        if (item->repeats <= repeatCount) break;
        root->reset();  // 0x77D2E0
    }

    f32 left = 0.0f;
    if (d != 0.0f && k != 0.0f) {
        left = d / k;
        if (left < 0.0001f) left = 0.0f;
    }

    ratio = root->ratio;
    return left;
}

f32 NodeItem::goForwardRatio(f32 dRatio, u32 goFlags) {
    // 0x77D0B0
    mb = Gear::Mat4{};
    if (frozenFor(goFlags)) return 0.0f;
    treeDt = tree ? tree->dt : 0.0f;
    Node* root = itemTree.root;
    if (!root) return 0.0f;
    f32 d = dRatio;
    while (d != 0.0f && item) {
        d = root->goForwardRatio(d, goFlags);
        magicBoxCompose(mb, root->mb);
        if (d == 0.0f) break;
        repeatCount = u8(repeatCount + 1);
        if (item->repeats <= repeatCount) break;
        root->reset();
    }

    ratio = root->ratio;
    return d;
}

u16 NodeItem::generateEdgeTree() {
    // 0x77C8F0: the item's tree generates into its own lists, which are appended to this tree's,
    // the children's indices moved by the lists' sizes; its root is its branch 0 (or leaf 0)
    itemTree.generate();
    const u16 branchBase = u16(tree->branches.size()), leafBase = u16(tree->leaves.size());
    for (LyN::EdgeAnimation::Branch b : itemTree.branches) {
        b.left = u16(b.left + ((b.left & LyN::EdgeAnimation::kBranch) ? branchBase : leafBase));
        b.right = u16(b.right + ((b.right & LyN::EdgeAnimation::kBranch) ? branchBase : leafBase));
        tree->branches.push_back(b);
    }

    for (const LyN::EdgeAnimation::Leaf& l : itemTree.leaves) tree->leaves.push_back(l);
    if (!itemTree.branches.empty()) return u16(branchBase | LyN::EdgeAnimation::kBranch);
    if (!itemTree.leaves.empty()) return u16(leafBase | LyN::EdgeAnimation::kLeaf);
    return 0;
}

}  // namespace LyN::Actions
