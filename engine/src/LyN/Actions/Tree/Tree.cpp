#include "Actions/Tree/Tree.h"

#include <algorithm>

#include "Actions/Tree/NodeAction.h"
#include "Actions/Tree/NodeAnim.h"
#include "Actions/Tree/NodeBlend.h"
#include "Gear/Logging/Log.h"
#include "Actions/Action.h"

// Tree (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Tree.cpp                           (no class of its own)
//   NodeItem.cpp                       (no class of its own)

namespace LyN::Actions {

Tree::~Tree() = default;

Node* Tree::adopt(std::unique_ptr<Node> n) {
    Node* p = n.get();

    // (the factory marks a new node changed, 0x77A2C0, before it has a father)
    p->flagsSet(Node::kAllDirty);
    nodes_.emplace(p, std::move(n));
    return p;
}

Node* Tree::nodeMake(u32 type) {
    // 0x6E8C10's allocation by type
    std::unique_ptr<Node> n;
    switch (type) {
        case Node::kAction:
            n = std::make_unique<NodeAction>(this);
            break;
        case Node::kItem:
            n = std::make_unique<NodeItem>(this);
            break;
        case Node::kAnim:
            n = std::make_unique<NodeAnim>(this);
            break;
        case Node::kMix:
            n = std::make_unique<NodeMix>(this);
            break;
        case Node::kBlend:
            n = std::make_unique<NodeBlend>(this);
            break;
        default: {
            // The node types layer, speed mix... aren't implemented (OT-0579)
            return nullptr;
        }
    }

    return adopt(std::move(n));
}

Node* Tree::nodeAdd(u32 type, Node* parent) {
    // 0x6E8C10: parent 0 makes it the root
    Node* n = nodeMake(type);
    if (!n) return nullptr;
    if (!parent)
        root = n;
    else
        n->fatherSet(parent);

    return n;
}

void Tree::nodeDelete(Node* node) {
    // 0x6E8020
    if (!node) return;
    node->flagsSet(Node::kAllDirty);
    node->fatherSet(nullptr);
    while (!node->children.empty()) nodeDelete(node->children.front());
    if (node == root) root = nullptr;
    std::erase(removals_, node);
    nodes_.erase(node);
}

Node* Tree::nodeByHandle(u32 handle) const {
    for (const auto& [p, n] : nodes_)
        if (n->handle == handle) return n.get();
    return nullptr;
}

bool Tree::owns(const Node* node) const { return nodes_.count(node) != 0; }

size_t Tree::nodeCount() const {
    size_t n = nodes_.size();
    for (const auto& [p, node] : nodes_)
        if (node->type == Node::kItem) n += static_cast<const NodeItem*>(node.get())->itemTree.nodeCount();
    return n;
}

Tree* Tree::itemTree(const void* t) {
    for (const auto& [p, n] : nodes_)
        if (n->type == Node::kItem && &static_cast<NodeItem*>(n.get())->itemTree == t)
            return &static_cast<NodeItem*>(n.get())->itemTree;
    return nullptr;
}

void Tree::clear() {
    // 0x6E7850: the variables, the root and what hangs from it, then the nodes left without a father
    variables_.clear();
    branches.clear();
    leaves.clear();
    if (root) nodeDelete(root);
    root = nullptr;
    while (!nodes_.empty()) {
        Node* n = nodes_.begin()->second.get();
        while (n->father) n = n->father;
        nodeDelete(n);
    }

    removals_.clear();
    nextHandle = 1;
}

void Tree::copyFrom(const TreeData& data) {
    // 0x6E7A80: the nodes with their handles (the clones, vt+0x4C), linked to their fathers in the
    // file's order, the root the source's, and the variables
    clear();
    std::vector<Node*> made;
    for (const TreeData::Node& d : data.nodes) {
        Node* n = nodeMake(d.type);
        made.push_back(n);
        if (!n) continue;
        n->handle = d.handle;
        if (d.type == Node::kAnim) {
            static_cast<NodeAnim*>(n)->trackListSet(d.trl, -1.0f, -1.0f);
        } else if (d.type == Node::kMix) {
            auto* m = static_cast<NodeMix*>(n);
            m->weights = d.weights;
            m->mode = d.mode;
            m->leadHandle = d.lead;
            m->mixFlags = d.mixFlags;
            m->bindings = d.bindings;
        }
    }

    for (size_t i = 0; i < data.nodes.size(); i++) {
        if (!made[i] || data.nodes[i].parent == -1) continue;
        if (Node* parent = nodeByHandle(u32(data.nodes[i].parent))) made[i]->fatherSet(parent);
    }

    root = made.empty() ? nullptr : made.front();
    if (root) root->flagsSet(Node::kAllDirty);
    for (const TreeData::Variable& v : data.variables) variables_[v.key] = v;
}

void Tree::removalQueue(Node* blend) {
    // 0x6E7690
    if (std::find(removals_.begin(), removals_.end(), blend) == removals_.end()) removals_.push_back(blend);
}

TreeData::Variable* Tree::variable(u32 key) {
    auto it = variables_.find(key);
    return it == variables_.end() ? nullptr : &it->second;
}

const Gear::Mat4& Tree::mb() const {
    // 0x6E8300 (DAT_00DB9218, the identity, without a root)
    static const Gear::Mat4 identity;
    return root ? root->mb : identity;
}

void Tree::preUpdate() {
    // 0x6E9080
    if (!root) return;
    flags |= 1;
    root->preUpdate();
    flags &= ~1u;
}

void Tree::weights() {
    // 0x6E9290: the root weighs 1, and the visitor 0xC9DC70 hands every node its share (+0x90),
    // which the signals carry (Actions/Tree/NodeAnim.h)
    if (!root) return;
    root->weight = 1.0f;
    root->weightsVisit();
}

void Tree::goForward(f32 frameDt, u32 goFlags) {
    // 0x6E8430, then 0x6E8130: the blends that finished, last queued first
    if (!root) return;
    dt = frameDt;
    root->goForward(frameDt, goFlags);
    while (!removals_.empty()) {
        Node* b = removals_.back();
        removals_.pop_back();
        static_cast<NodeBlend*>(b)->remove();
    }
}

void Tree::generate() {
    // 0x6E8230
    branches.clear();
    leaves.clear();
    if (root && root->generateEdgeTree() == 0) {
        branches.clear();
        leaves.clear();
    }
}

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
