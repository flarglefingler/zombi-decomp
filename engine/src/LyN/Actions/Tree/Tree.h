#pragma once

#include <memory>
#include <unordered_map>
#include <vector>

#include "Actions/Action.h"
#include "Actions/Tree/Node.h"
#include "EdgeAnimation/AnimationTrackList.h"

// The action tree and the item node that holds one (docs/formats/animation.md 3).
//   Tree      the tree of nodes an action kit component plays: node factory, variables, the blend lists the
//             job evaluates, and the component's per-frame calls (ACT_Tree, constructor 0x6E6E80).
//   NodeItem  the item node (type 3): one item of an action node's action, played through a Tree of its own,
//             which is why the two classes share this file (NodeItem needs the complete Tree type).
// Was: Tree.h / Tree.cpp (Tree), NodeItem.h / NodeItem.cpp (NodeItem).

namespace LyN::Actions {

struct ActionTable;
class CurSignals;

// An action tree (ACT_Tree, constructor 0x6E6E80; docs/formats/animation.md 3): the nodes an
// action kit component plays (the component's own at +0xFF0, and one inside each item node),
// their variables, and the blend lists the job evaluates. The component runs it every frame
// (Actions/ActionModifier.h, 0x805DE0).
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

    Node* root = nullptr;                              // +0x08
    std::vector<LyN::EdgeAnimation::Branch> branches;  // +0x6C
    std::vector<LyN::EdgeAnimation::Leaf> leaves;      // +0x78
    CurSignals* signals = nullptr;       // +0x84: the component's crossed signals (an item's tree: its tree's)
    const ActionTable* table = nullptr;  // +0x90: the component's actions (an item's tree: its tree's)

    // +0x8C: the skeleton the anims sample their magic box on (the component's, +0xFEC; an item's
    // tree: its tree's); null without an Edge skeleton
    const LyN::EdgeAnimation::Skeleton* skeleton = nullptr;
    u32 nextHandle = 1;  // +0x98
    f32 dt = 0;          // +0x9C
    u32 flags = 0;       // +0xA0

private:
    // Takes ownership of a new node (marked changed, as the factory does) and returns it.
    Node* adopt(std::unique_ptr<Node> node);

    std::unordered_map<const Node*, std::unique_ptr<Node>> nodes_;  // +0x0C (the exe's map is by handle)
    std::unordered_map<u32, TreeData::Variable> variables_;         // +0x4C
    std::vector<Node*> removals_;                                   // +0xA8
};

// The action item node (type 3, 0x160 bytes, vtable 0xCA7150, constructor 0x77C590): one item of
// an action node's action, played through a tree of its own (+0xA8, the item's tree copied, or an
// anim node for a plain track list), with its repeats and play-speed factor
// (docs/formats/animation.md 3.3).
class NodeItem final : public Node {
public:
    explicit NodeItem(Tree* tree);

    // 0x77D330: the item it plays; its tree made from the item's (or an anim node for its .trl),
    // from the start.
    void itemSet(const LyN::Actions::Item* newItem);

    void reset() override;                               // 0x77D300: repeats 0, the tree's root reset
    void preUpdate() override;                           // 0x77D2B0
    f32 time() const override;                           // 0x77CC40
    f32 totalPlayTime() override;                        // 0x77CCF0
    void setRatio(f32 newRatio) override;                  // 0x77D480
    f32 goForward(f32 dt, u32 flags) override;           // 0x77CE10
    f32 goForwardRatio(f32 dRatio, u32 flags) override;  // 0x77D0B0
    u16 generateEdgeTree() override;                     // 0x77C8F0

    // 0x77C6F0 with the weight visitor (0x77D530): its tree's root gets its share
    void weightsVisit() override;

    // 0x77C6F0 with the action visitor: its tree's nodes
    void actionVisit(u16 action) override;

    const LyN::Actions::Item* item = nullptr;  // +0xA0
    u8 repeatCount = 0;        // +0xA4
    Tree itemTree;             // +0xA8 (its root at +0xB0)
    f32 treeDt = 0;            // +0x144: the tree's dt at the last goForward
    f32 speed = 1;             // +0x15C

private:
    f32 speedFactor() const { return (item ? item->freqMul : 1.0f) * speed; }
};

}  // namespace LyN::Actions
