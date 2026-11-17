#pragma once

#include <memory>
#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// A node of an action tree (ACT_Node; base constructor 0x77A0D0; docs/formats/animation.md 3.2).
// The virtuals are the exe's vtable slots. Nodes belong to their tree (Actions/Tree/Tree.h), which makes
// and deletes them; a node refers to its father and children by pointer, and the natives take a
// node's pointer as its handle, as the exe's do.
namespace LyN::Actions {

class Tree;

class Node {
public:
    // The node types of the factory (0x6E8C10) the engine implements; 7 to 10 (layer, speed mix...)
    // aren't.
    enum Type : u32 { kAction = 2, kItem = 3, kAnim = 4, kMix = 5, kBlend = 6 };

    // Flag bits (+0x1C): 0x1 frozen (skipped by a goForward with flag 1), 0x4 the total play time
    // is out of date, 0x10000 a mix's weight totals are; 0x7FFFFFFE everything changed. Bits 0x2 and
    // 0x4 go up to the fathers (0x77A2C0).
    static constexpr u32 kFrozen = 1;
    static constexpr u32 kTotalDirty = 4;
    static constexpr u32 kWeightsDirty = 0x10000;
    static constexpr u32 kAllDirty = 0x7FFFFFFE;

    // The two bits that go up to the fathers (0x2 and 0x4, kTotalDirty), the ones a new node starts
    // with (+0x1C). [I] the name: it says what flagsSet does with them
    static constexpr u32 kGoUpToFathers = 6;

    Node(Tree* tree, u32 type);  // 0x77A0D0
    virtual ~Node() = default;
    Node(const Node&) = delete;
    Node& operator=(const Node&) = delete;

    // --- vtable ---
    virtual void reset();                                       // +0x08 (base 0x77A6C0: ratio 0, the children reset)
    virtual void preUpdate() {}                                 // +0x0C: variables into the tree (tree flag 1)
    virtual void childAdd(Node* child);                         // +0x10 (0x77A270)
    virtual void childRemove(Node* child);                      // +0x14 (0x77A610)
    virtual f32 time() const { return -1.0f; }                  // +0x1C
    virtual f32 totalPlayTime() { return -1.0f; }               // +0x20: −1 none
    virtual void setRatio(f32 ratio);                           // +0x24 (base 0x77A7C0: clamped, the children too)
    virtual f32 goForward(f32 dt, u32 goFlags) = 0;             // +0x28: returns the time left over
    virtual f32 goForwardRatio(f32 dRatio, u32 goFlags) = 0;    // +0x2C: returns the ratio left over

    // +0x30: a leaf (0x8000 |) or branch (0x4000 |) of the tree's lists, 0 none
    virtual u16 generateEdgeTree() = 0;

    // +0x04 (accept) with the weight visitor (0xC9DC70, from the tree's 0x6E9290): the node hands
    // its children their share of the pose (+0x90), then they do the same. The base visits the
    // children.
    virtual void weightsVisit();

    // +0x04 with the visitor 0xCA7124 (0x77BB10, an action node set to an action): every anim
    // under the node takes the action's number (+0x120). The base visits the children.
    virtual void actionVisit(u16 action);

    // --- base ---
    // 0x77A2C0: flags |= bits; bits 0x2 / 0x4 go on up the fathers.
    void flagsSet(u32 bits);

    // 0x77A750: taken off the old father (who is marked changed) and given to the new one.
    void fatherSet(Node* newFather);

    // 0x77A300: the child's index, −1 if it isn't one.
    int childIndex(const Node* child) const;
    bool frozenFor(u32 goFlags) const { return (goFlags & 1) && (flags & kFrozen); }

    Tree* tree;                   // +0x14
    const u32 type;               // +0x9C
    f32 ratio = 0;                // +0x18: 0..1, −1 none
    u32 flags = kGoUpToFathers;   // +0x1C
    u32 handle = 0;               // +0x20: the tree's counter (+0x98) when it was made
    Node* father = nullptr;       // +0x24

    // +0x2C (and +0x3C, the same list but for one case, Actions/Tree/NodeBlend.cpp)
    std::vector<Node*> children;

    f32 weight = 1;               // +0x90: the share of the whole pose (the weight visitor; signals)
    f32 cachedTotal = -1;         // +0x98: the total play time while kTotalDirty is clear

    // +0x50: the magic box's move over the node's last goForward (Actions/Action.h), a row-vector
    // matrix; identity from the constructor, and again at the start of every goForward and
    // goForwardRatio, before the frozen test
    Gear::Mat4 mb;
};

}  // namespace LyN::Actions
