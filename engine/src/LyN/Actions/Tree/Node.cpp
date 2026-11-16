#include "Actions/Tree/Node.h"

#include <algorithm>

#include "Actions/Tree/Tree.h"

namespace LyN::Actions {

Node::Node(Tree* tree, u32 type) : tree(tree), type(type) {
    // 0x77A0D0: the handle is the tree's counter, which counts on
    handle = tree ? tree->nextHandle++ : u32(-1);
}

void Node::reset() {
    // 0x77A6C0
    ratio = 0;
    for (Node* c : children) c->reset();
}

void Node::childAdd(Node* child) {
    // 0x77A270 (0x77A520: not already a child)
    if (childIndex(child) >= 0) return;
    child->father = this;
    children.push_back(child);
}

void Node::childRemove(Node* child) {
    // 0x77A610
    const int i = childIndex(child);
    if (i < 0) return;
    child->father = nullptr;
    children.erase(children.begin() + i);
}

void Node::setRatio(f32 r) {
    // 0x77A7C0
    ratio = r - 0.0f < 0.0f ? 0.0f : (1.0f - r < 0.0f ? 1.0f : r);
    for (Node* c : children) c->setRatio(ratio);
}

void Node::flagsSet(u32 bits) {
    // 0x77A2C0
    flags |= bits;
    if (father && (bits & 6)) father->flagsSet(bits & 6);
}

void Node::fatherSet(Node* f) {
    // 0x77A750
    if (f == father) return;
    if (father) {
        flagsSet(kAllDirty);
        father->childRemove(this);
    }

    if (f) {
        f->childAdd(this);
        flagsSet(kAllDirty);
    }
}

void Node::weightsVisit() {
    for (Node* c : children) c->weightsVisit();
}

void Node::actionVisit(u16 action) {
    for (Node* c : children) c->actionVisit(action);
}

int Node::childIndex(const Node* child) const {
    const auto it = std::find(children.begin(), children.end(), child);
    return it == children.end() ? -1 : int(it - children.begin());
}

}  // namespace LyN::Actions
