#pragma once

#include <utility>
#include <vector>

#include "Actions/Tree/Node.h"

// NodeBlend (header): the two nodes of an action tree that combine children (docs/formats/animation.md 3).
//   NodeBlend  type 6: a crossfade of two sides (new and old) made at run time when an action changes; it removes
//              itself when the fade is over.
//   NodeMix    type 5: any number of children blended by weights that follow tree variables.
// Was: NodeBlend.h (NodeBlend) and NodeMix.h (NodeMix).

namespace LyN::Actions {

// The blend node (type 6, 0xB0 bytes, vtable 0xCA72A0, constructor 0x780350): a crossfade made
// at run time, when an action changes with a transition (0x77C0D0) or an item into the next with
// blend frames (0x77A440). Child 0 is the new side, child 1 the old; the new one's share r goes
// from 0 to 1 over the duration in the tree's time, a linear crossfade, after which the node is
// removed and the new side takes its place (docs/formats/animation.md 3.4).
class NodeBlend final : public Node {
public:
    explicit NodeBlend(Tree* tree) : Node(tree, kBlend) {}

    // Transition flags (+0xA8): 0x1 the sides go forward in step (by ratio), 0x2 the old side is
    // frozen, 0x4 the new one.
    static constexpr u32 kInStep = 1, kOldFrozen = 2, kNewFrozen = 4;

    void preUpdate() override;                            // 0x7813C0
    f32 totalPlayTime() override;                         // 0x780B90
    f32 goForward(f32 dt, u32 goFlags) override;          // 0x780D70
    f32 goForwardRatio(f32 dRatio, u32 goFlags) override; // 0x780EB0
    u16 generateEdgeTree() override;                      // 0x780920

    // 0x7804D0 with the weight visitor (0x781520): the new side r of the node's share, the old
    // side the rest
    void weightsVisit() override;

    // 0x781460 (the tree's 0x6E8130, after a goForward that finished it): the new side takes the
    // node's place, and the node goes with the old side.
    void remove();

    f32 r = 0;              // +0xA0: the new side's share
    f32 duration = 0;       // +0xA4 (s)
    u32 blendFlags = 0;     // +0xA8

private:
    void advance();                                 // r by the tree's dt; queued for removal at 1
    f32 goForwardApart(f32 dt, u32 goFlags);        // 0x781040
    f32 goForwardInStep(f32 dt, u32 goFlags);       // 0x781180
    void magicBoxCombine();                         // 0x780570
};

// The mix node (type 5, 0xF0 bytes, vtable 0xCA71A8, constructor 0x77D8E0): its children blended
// by weight, the weights following tree variables. In mode 0 (every shipped mix) the children play
// in step, at a ratio that goes round once per weight-averaged duration (docs/formats/animation.md
// 3.2).
class NodeMix final : public Node {
public:
    explicit NodeMix(Tree* tree) : Node(tree, kMix) {}

    // The modes (+0xB0): 0 the children play in step, 1 by the lead child, 2 none
    static constexpr i32 kModeInStep = 0, kModeByLead = 1, kModeNone = 2;

    void preUpdate() override;                            // 0x77FCE0
    void childAdd(Node* child) override;                  // 0x77DD60: a new child's weight 1
    void childRemove(Node* child) override;               // 0x77FE90: its weight slot too
    f32 totalPlayTime() override;                         // 0x77EF80
    f32 goForward(f32 dt, u32 goFlags) override;          // 0x77F220
    f32 goForwardRatio(f32 dRatio, u32 goFlags) override; // 0x77F430
    u16 generateEdgeTree() override;                      // 0x77E810

    // 0x77DCC0 with the weight visitor (0x7800F0): each child gets the node's share × its weight
    // over the total weight (0 when the total isn't positive)
    void weightsVisit() override;

    std::vector<f32> weights;                        // +0xA4, count +0xA8
    i32 mode = kModeInStep;                          // +0xB0: 0 in step, 1 by the lead, 2 none
    i32 leadHandle = -1;                             // +0xB8
    u32 mixFlags = 0;                                // +0xC4
    std::vector<std::pair<u32, u32>> bindings;       // +0xC8: (weight slot, variable key)

private:
    void weightTotals();       // 0x7801F0: +0xBC all the weights, +0xC0 those of timed children
    f32 totalWeight();         // 0x77F1E0
    f32 timedWeight();         // 0x77F1A0
    f32 goForwardInStep(f32 dt, u32 goFlags);  // 0x77F850 (mode 0)
    void magicBoxCombine();                  // 0x77DE00

    // 0x77E9D0: the live children [first, first + count) split in halves, `share` the part of the
    // whole the range weighs.
    u16 generate(u32 first, u32 count, const std::vector<u32>& live, f32 share);

    f32 totalWeight_ = 0, timedWeight_ = 0;  // +0xBC, +0xC0
};

}  // namespace LyN::Actions
