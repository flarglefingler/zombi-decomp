#include "Actions/Tree/Tree.h"

#include <algorithm>

#include "Actions/Tree/NodeAction.h"
#include "Actions/Tree/NodeAnim.h"
#include "Actions/Tree/NodeBlend.h"
#include "Gear/Logging/Log.h"
#include "Actions/Action.h"

// The action tree and the item node that holds one (docs/formats/animation.md 3).
//   Tree      the node factory (0x6E8C10), the deletion and lookup of nodes, the variables, the blend lists and
//             the component's per-frame calls: preUpdate, weights, goForward, generate.
//   NodeItem  the item node (type 3): plays one item of an action through a Tree of its own, with the item's
//             repeats and play-speed factor; it sits after Tree because it needs the complete Tree type.
// Was: Tree.cpp (Tree), NodeItem.cpp (NodeItem).

namespace LyN::Actions {

namespace {

// Tree::flags bit 1: set while the tree runs its preUpdate (0x6E9080; NodeAction.cpp reads it as `flags & 1`).
constexpr u32 kTreePreUpdating = 1;

// What is left over of a goForward below this counts as nothing (0x77CE10, "dropped below 0.0001").
constexpr f32 kMinTimeLeft = 0.0001f;

}  // namespace

Tree::~Tree() = default;

Node* Tree::adopt(std::unique_ptr<Node> node) {
    Node* adopted = node.get();

    // (the factory marks a new node changed, 0x77A2C0, before it has a father)
    adopted->flagsSet(Node::kAllDirty);
    nodes_.emplace(adopted, std::move(node));

    return adopted;
}

Node* Tree::nodeMake(u32 type) {
    // 0x6E8C10's allocation by type
    std::unique_ptr<Node> node;
    switch (type) {
        case Node::kAction:
            node = std::make_unique<NodeAction>(this);
            break;
        case Node::kItem:
            node = std::make_unique<NodeItem>(this);
            break;
        case Node::kAnim:
            node = std::make_unique<NodeAnim>(this);
            break;
        case Node::kMix:
            node = std::make_unique<NodeMix>(this);
            break;
        case Node::kBlend:
            node = std::make_unique<NodeBlend>(this);
            break;
        default: {
            // The node types layer, speed mix... aren't implemented (OT-0579)
            return nullptr;
        }
    }

    return adopt(std::move(node));
}

Node* Tree::nodeAdd(u32 type, Node* parent) {
    // 0x6E8C10: parent 0 makes it the root
    Node* node = nodeMake(type);
    if (!node) return nullptr;

    if (!parent)
        root = node;
    else
        node->fatherSet(parent);

    return node;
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
    for (const auto& [key, node] : nodes_)
        if (node->handle == handle) return node.get();
    return nullptr;
}

bool Tree::owns(const Node* node) const { return nodes_.count(node) != 0; }

size_t Tree::nodeCount() const {
    size_t count = nodes_.size();
    for (const auto& [key, node] : nodes_)
        if (node->type == Node::kItem) count += static_cast<const NodeItem*>(node.get())->itemTree.nodeCount();
    return count;
}

Tree* Tree::itemTree(const void* treeHandle) {
    for (const auto& [key, node] : nodes_)
        if (node->type == Node::kItem && &static_cast<NodeItem*>(node.get())->itemTree == treeHandle)
            return &static_cast<NodeItem*>(node.get())->itemTree;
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
        Node* node = nodes_.begin()->second.get();
        while (node->father) node = node->father;
        nodeDelete(node);
    }

    removals_.clear();
    nextHandle = 1;
}

void Tree::copyFrom(const TreeData& data) {
    // 0x6E7A80: the nodes with their handles (the clones, vt+0x4C), linked to their fathers in the
    // file's order, the root the source's, and the variables
    clear();
    std::vector<Node*> made;
    for (const TreeData::Node& source : data.nodes) {
        Node* node = nodeMake(source.type);
        made.push_back(node);
        if (!node) continue;

        node->handle = source.handle;
        if (source.type == Node::kAnim) {
            static_cast<NodeAnim*>(node)->trackListSet(source.trl, -1.0f, -1.0f);
        } else if (source.type == Node::kMix) {
            auto* mix = static_cast<NodeMix*>(node);
            mix->weights = source.weights;
            mix->mode = source.mode;
            mix->leadHandle = source.lead;
            mix->mixFlags = source.mixFlags;
            mix->bindings = source.bindings;
        }
    }

    for (size_t i = 0; i < data.nodes.size(); i++) {
        if (!made[i] || data.nodes[i].parent == -1) continue;
        if (Node* parent = nodeByHandle(u32(data.nodes[i].parent))) made[i]->fatherSet(parent);
    }

    root = made.empty() ? nullptr : made.front();
    if (root) root->flagsSet(Node::kAllDirty);

    for (const TreeData::Variable& variable : data.variables) variables_[variable.key] = variable;
}

void Tree::removalQueue(Node* blend) {
    // 0x6E7690
    if (std::find(removals_.begin(), removals_.end(), blend) == removals_.end()) removals_.push_back(blend);
}

TreeData::Variable* Tree::variable(u32 key) {
    auto found = variables_.find(key);
    return found == variables_.end() ? nullptr : &found->second;
}

const Gear::Mat4& Tree::mb() const {
    // 0x6E8300 (DAT_00DB9218, the identity, without a root)
    static const Gear::Mat4 identity;
    return root ? root->mb : identity;
}

void Tree::preUpdate() {
    // 0x6E9080
    if (!root) return;

    flags |= kTreePreUpdating;
    root->preUpdate();
    flags &= ~kTreePreUpdating;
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
        Node* blend = removals_.back();
        removals_.pop_back();
        static_cast<NodeBlend*>(blend)->remove();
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

// ---------------------------------------------------------------------------------------------------------------
// NodeItem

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

void NodeItem::itemSet(const LyN::Actions::Item* newItem) {
    // 0x77D330
    item = newItem;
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

void NodeItem::setRatio(f32 newRatio) {
    // 0x77D480: its own clamped, the tree's root given the value as is
    // (kept as the nested ternary: an if chain compiles to other instructions, checked)
    ratio = newRatio - 0.0f < 0.0f ? 0.0f : (1.0f - newRatio < 0.0f ? 1.0f : newRatio);
    if (itemTree.root) itemTree.root->setRatio(newRatio);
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

    const f32 factor = speedFactor();
    f32 remaining = dt * factor;
    while (remaining != 0.0f && item) {
        remaining = root->goForward(remaining, goFlags);
        magicBoxCompose(mb, root->mb);
        if (remaining == 0.0f) break;

        repeatCount = u8(repeatCount + 1);
        if (item->repeats <= repeatCount) break;

        root->reset();  // 0x77D2E0
    }

    f32 left = 0.0f;
    if (remaining != 0.0f && factor != 0.0f) {
        left = remaining / factor;
        if (left < kMinTimeLeft) left = 0.0f;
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

    f32 remaining = dRatio;
    while (remaining != 0.0f && item) {
        remaining = root->goForwardRatio(remaining, goFlags);
        magicBoxCompose(mb, root->mb);
        if (remaining == 0.0f) break;

        repeatCount = u8(repeatCount + 1);
        if (item->repeats <= repeatCount) break;

        root->reset();
    }

    ratio = root->ratio;
    return remaining;
}

u16 NodeItem::generateEdgeTree() {
    // 0x77C8F0: the item's tree generates into its own lists, which are appended to this tree's,
    // the children's indices moved by the lists' sizes; its root is its branch 0 (or leaf 0)
    itemTree.generate();

    const u16 branchBase = u16(tree->branches.size());
    const u16 leafBase = u16(tree->leaves.size());
    for (LyN::EdgeAnimation::Branch branch : itemTree.branches) {
        branch.left = u16(branch.left + ((branch.left & LyN::EdgeAnimation::kBranch) ? branchBase : leafBase));
        branch.right = u16(branch.right + ((branch.right & LyN::EdgeAnimation::kBranch) ? branchBase : leafBase));
        tree->branches.push_back(branch);
    }

    for (const LyN::EdgeAnimation::Leaf& leaf : itemTree.leaves) tree->leaves.push_back(leaf);

    if (!itemTree.branches.empty()) return u16(branchBase | LyN::EdgeAnimation::kBranch);
    if (!itemTree.leaves.empty()) return u16(leafBase | LyN::EdgeAnimation::kLeaf);
    return 0;
}

}  // namespace LyN::Actions
