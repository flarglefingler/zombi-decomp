#include "Actions/Tree/Tree.h"

#include <algorithm>

#include "Actions/Tree/NodeAction.h"
#include "Actions/Tree/NodeAnim.h"
#include "Actions/Tree/NodeBlend.h"
#include "Actions/Tree/NodeItem.h"
#include "Actions/Tree/NodeMix.h"
#include "Gear/Logging/Log.h"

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
            static bool warned = false;
            if (!warned) LOG_WARN("ACT: node type %u (layer, speed mix...) isn't implemented", type);
            warned = true;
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

}  // namespace LyN::Actions
