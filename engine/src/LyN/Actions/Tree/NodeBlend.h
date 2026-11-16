#pragma once

#include "Actions/Tree/Node.h"

// The blend node (type 6, 0xB0 bytes, vtable 0xCA72A0, constructor 0x780350): a crossfade made
// at run time, when an action changes with a transition (0x77C0D0) or an item into the next with
// blend frames (0x77A440). Child 0 is the new side, child 1 the old; the new one's share r goes
// from 0 to 1 over the duration in the tree's time, a linear crossfade, after which the node is
// removed and the new side takes its place (docs/formats/animation.md 3.4).
namespace LyN::Actions {

class NodeBlend final : public Node {
public:
    explicit NodeBlend(Tree* tree) : Node(tree, kBlend) {}

    // Transition flags (+0xA8): 0x1 the sides go forward in step (by ratio), 0x2 the old side is
    // frozen, 0x4 the new one.
    static constexpr u32 kInStep = 1, kOldFrozen = 2, kNewFrozen = 4;

    void preUpdate() override;                            // 0x7813C0
    f32 totalPlayTime() override;                         // 0x780B90
    f32 goForward(f32 dt, u32 flags) override;            // 0x780D70
    f32 goForwardRatio(f32 dRatio, u32 flags) override;   // 0x780EB0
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
    f32 goForwardApart(f32 dt, u32 flags);          // 0x781040
    f32 goForwardInStep(f32 dt, u32 flags);         // 0x781180
    void magicBoxCombine();                         // 0x780570
};

}  // namespace LyN::Actions
