#pragma once

#include <utility>
#include <vector>

#include "Actions/Tree/Node.h"

// The mix node (type 5, 0xF0 bytes, vtable 0xCA71A8, constructor 0x77D8E0): its children blended
// by weight, the weights following tree variables. In mode 0 (every shipped mix) the children play
// in step, at a ratio that goes round once per weight-averaged duration (docs/formats/animation.md
// 3.2).
namespace LyN::Actions {

class NodeMix final : public Node {
public:
    explicit NodeMix(Tree* tree) : Node(tree, kMix) {}

    void preUpdate() override;                            // 0x77FCE0
    void childAdd(Node* child) override;                  // 0x77DD60: a new child's weight 1
    void childRemove(Node* child) override;               // 0x77FE90: its weight slot too
    f32 totalPlayTime() override;                         // 0x77EF80
    f32 goForward(f32 dt, u32 flags) override;            // 0x77F220
    f32 goForwardRatio(f32 dRatio, u32 flags) override;   // 0x77F430
    u16 generateEdgeTree() override;                      // 0x77E810

    // 0x77DCC0 with the weight visitor (0x7800F0): each child gets the node's share × its weight
    // over the total weight (0 when the total isn't positive)
    void weightsVisit() override;

    std::vector<f32> weights;                        // +0xA4, count +0xA8
    i32 mode = 0;                                    // +0xB0: 0 in step, 1 by the lead, 2 none
    i32 leadHandle = -1;                             // +0xB8
    u32 mixFlags = 0;                                // +0xC4
    std::vector<std::pair<u32, u32>> bindings;       // +0xC8: (weight slot, variable key)

private:
    void weightTotals();       // 0x7801F0: +0xBC all the weights, +0xC0 those of timed children
    f32 totalWeight();         // 0x77F1E0
    f32 timedWeight();         // 0x77F1A0
    f32 goForwardInStep(f32 dt, u32 flags);  // 0x77F850 (mode 0)
    void magicBoxCombine();                  // 0x77DE00

    // 0x77E9D0: the live children [first, first + count) split in halves, `share` the part of the
    // whole the range weighs.
    u16 generate(u32 first, u32 count, const std::vector<u32>& live, f32 share);

    f32 totalWeight_ = 0, timedWeight_ = 0;  // +0xBC, +0xC0
};

}  // namespace LyN::Actions
