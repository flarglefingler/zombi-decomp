#pragma once

#include "Actions/Action.h"
#include "Actions/Tree/Node.h"
#include "Actions/Tree/Tree.h"

// The action item node (type 3, 0x160 bytes, vtable 0xCA7150, constructor 0x77C590): one item of
// an action node's action, played through a tree of its own (+0xA8, the item's tree copied, or an
// anim node for a plain track list), with its repeats and play-speed factor
// (docs/formats/animation.md 3.3).
namespace LyN::Actions {

class NodeItem final : public Node {
public:
    explicit NodeItem(Tree* tree);

    // 0x77D330: the item it plays; its tree made from the item's (or an anim node for its .trl),
    // from the start.
    void itemSet(const LyN::Actions::Item* item);

    void reset() override;                                // 0x77D300: repeats 0, the tree's root reset
    void preUpdate() override;                            // 0x77D2B0
    f32 time() const override;                            // 0x77CC40
    f32 totalPlayTime() override;                         // 0x77CCF0
    void setRatio(f32 ratio) override;                    // 0x77D480
    f32 goForward(f32 dt, u32 flags) override;            // 0x77CE10
    f32 goForwardRatio(f32 dRatio, u32 flags) override;   // 0x77D0B0
    u16 generateEdgeTree() override;                      // 0x77C8F0

    // 0x77C6F0 with the weight visitor (0x77D530): its tree's root gets its share
    void weightsVisit() override;

    // 0x77C6F0 with the action visitor: its tree's nodes
    void actionVisit(u16 action) override;

    const LyN::Actions::Item* item = nullptr;  // +0xA0
    u8 repeatCount = 0;          // +0xA4
    Tree itemTree;               // +0xA8 (its root at +0xB0)
    f32 treeDt = 0;              // +0x144: the tree's dt at the last goForward
    f32 speed = 1;               // +0x15C

private:
    f32 speedFactor() const { return (item ? item->freqMul : 1.0f) * speed; }
};

}  // namespace LyN::Actions
