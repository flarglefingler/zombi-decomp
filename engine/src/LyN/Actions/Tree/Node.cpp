// Node: the base of every node of an action tree (docs/formats/animation.md 3.2). It holds what all
// node types share (ratio, flags, father, children, weight, the magic box's move) and the exe's
// base behaviour of the virtuals (reset, childAdd, childRemove, setRatio, the two visitors), which
// the node classes (NodeAction, NodeAnim, NodeBlend, Tree's NodeItem) override or call. Also the
// flag propagation up the fathers (flagsSet) and the father change (fatherSet).
// Built with -ffp-contract=off like the other node files.

#include "Actions/Tree/Node.h"

#include <algorithm>

#include "Actions/Tree/Tree.h"

namespace LyN::Actions {

namespace {

// A node made without a tree has no handle (the tree's counter, +0x98, hands them out)
constexpr u32 kNoHandle = 0xFFFFFFFFu;

}  // namespace

Node::Node(Tree* tree, u32 type) : tree(tree), type(type) {
    // 0x77A0D0: the handle is the tree's counter, which counts on
    handle = tree ? tree->nextHandle++ : kNoHandle;
}

void Node::reset() {
    // 0x77A6C0
    ratio = 0;
    for (Node* child : children) child->reset();
}

void Node::childAdd(Node* child) {
    // 0x77A270 (0x77A520: not already a child)
    if (childIndex(child) >= 0) return;

    child->father = this;
    children.push_back(child);
}

void Node::childRemove(Node* child) {
    // 0x77A610
    const int index = childIndex(child);
    if (index < 0) return;

    child->father = nullptr;
    children.erase(children.begin() + index);
}

void Node::setRatio(f32 newRatio) {
    // 0x77A7C0: clamped to 0..1, the exe's compare order (a nested ternary is kept: the if chain
    // compiles to other instructions)
    ratio = newRatio - 0.0f < 0.0f ? 0.0f : (1.0f - newRatio < 0.0f ? 1.0f : newRatio);
    for (Node* child : children) child->setRatio(ratio);
}

void Node::flagsSet(u32 bits) {
    // 0x77A2C0
    flags |= bits;
    if (father && (bits & kGoUpToFathers)) father->flagsSet(bits & kGoUpToFathers);
}

void Node::fatherSet(Node* newFather) {
    // 0x77A750
    if (newFather == father) return;

    if (father) {
        flagsSet(kAllDirty);
        father->childRemove(this);
    }

    if (newFather) {
        newFather->childAdd(this);
        flagsSet(kAllDirty);
    }
}

void Node::weightsVisit() {
    for (Node* child : children) child->weightsVisit();
}

void Node::actionVisit(u16 action) {
    for (Node* child : children) child->actionVisit(action);
}

int Node::childIndex(const Node* child) const {
    const auto found = std::find(children.begin(), children.end(), child);

    return found == children.end() ? -1 : int(found - children.begin());
}

}  // namespace LyN::Actions
