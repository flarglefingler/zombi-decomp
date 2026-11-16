#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "Actions/Action.h"
#include "Actions/Tree/Node.h"
#include "EdgeAnimation/Blend.h"

// An action tree (ACT_Tree, constructor 0x6E6E80; docs/formats/animation.md 3): the nodes an
// action kit component plays (the component's own at +0xFF0, and one inside each item node),
// their variables, and the blend lists the job evaluates. The component runs it every frame
// (Actions/ActionModifier.h, 0x805DE0).
namespace LyN::Actions {

struct ActionTable;
class CurSignals;

class Tree {
public:
    Tree() = default;
    ~Tree();
    Tree(const Tree&) = delete;
    Tree& operator=(const Tree&) = delete;

    // The factory (0x6E8C10): a node of that type in this tree. nodeAdd gives it `parent` for
    // father (0x77A750), or makes it the root when `parent` is null; nodeMake leaves it without a
    // father. Null for a type the engine doesn't implement (7..10: logged).
    Node* nodeAdd(u32 type, Node* parent);
    Node* nodeMake(u32 type);

    // 0x6E8020: the node, its children and theirs, off the tree and deleted.
    void nodeDelete(Node* node);

    // 0x6E8330: the node with that handle, null if none.
    Node* nodeByHandle(u32 handle) const;

    // Whether the node is one of this tree's (the natives' check of a handle).
    bool owns(const Node* node) const;

    // Tools: how many nodes the tree holds, its item nodes' own trees' included.
    size_t nodeCount() const;

    // The item node whose tree this is, among this tree's nodes (the natives' check of a tree
    // handle), or null.
    Tree* itemTree(const void* tree);

    // 0x6E7850: every node and variable gone; the handles count from 1 again.
    void clear();

    // 0x6E7A80: a copy of an item's tree from its action (nodes with their handles, fathers,
    // variables), after a clear.
    void copyFrom(const TreeData& data);

    // 0x6E7690: a finished blend node, removed after the goForward.
    void removalQueue(Node* blend);

    // --- the component's frame (0x805DE0) ---
    void preUpdate();                  // 0x6E9080: the root's vt+0x0C with tree flag 1
    void weights();                    // 0x6E9290: the root weighs 1, the visitor hands the rest their shares
    void goForward(f32 dt, u32 flags); // 0x6E8430: dt kept at +0x9C, the root's goForward, 0x6E8130
    void generate();                   // 0x6E8230: the lists cleared, the root's generateEdgeTree

    // Variables (+0x4C, a map by key; 0x6E83B0): null when there's none.
    TreeData::Variable* variable(u32 key);

    // 0x6E8300: the tree's magic-box move, its root's +0x50 (identity without a root).
    const Gear::Mat4& mb() const;

    Node* root = nullptr;                    // +0x08
    std::vector<LyN::EdgeAnimation::Branch> branches;      // +0x6C
    std::vector<LyN::EdgeAnimation::Leaf> leaves;          // +0x78
    CurSignals* signals = nullptr;           // +0x84: the component's crossed signals (an item's tree: its tree's)
    const ActionTable* table = nullptr;      // +0x90: the component's actions (an item's tree: its tree's)

    // +0x8C: the skeleton the anims sample their magic box on (the component's, +0xFEC; an item's
    // tree: its tree's); null without an Edge skeleton
    const LyN::EdgeAnimation::Skeleton* skeleton = nullptr;
    u32 nextHandle = 1;                      // +0x98
    f32 dt = 0;                              // +0x9C
    u32 flags = 0;                           // +0xA0

private:
    std::unordered_map<const Node*, std::unique_ptr<Node>> nodes_;  // +0x0C (the exe's map is by handle)
    std::unordered_map<u32, TreeData::Variable> variables_; // +0x4C
    std::vector<Node*> removals_;                           // +0xA8
    Node* adopt(std::unique_ptr<Node> n);
};

}  // namespace LyN::Actions
