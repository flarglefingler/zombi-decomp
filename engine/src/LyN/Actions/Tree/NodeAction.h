#pragma once

#include "Actions/Action.h"
#include "Actions/Tree/Node.h"

// The action node (type 2, 0xC0 bytes, vtable 0xCA6F78, constructor 0x77A8C0): plays one of the
// component's actions, item after item (one item node each), looping on the action's loop item,
// and changes action with its transitions (docs/formats/animation.md 3.3, 3.4). The gamecode
// drives it through ACT_NodeAction* (Actions/ActionNatives.h).
namespace LyN::Actions {

class NodeItem;
class NodeBlend;

class NodeAction final : public Node {
public:
    // "No action" (+0xA6 number, +0xA8 pending action) and "no item" (+0xA4 current item index):
    // the values the node starts with
    static constexpr u16 kNoAction = 0xFFFF;
    static constexpr u8 kNoItem = 0xFF;

    explicit NodeAction(Tree* tree) : Node(tree, kAction) {}

    // 0x77BE50 (ACT_NodeActionSet, ACT_CurSet): nothing for an empty slot; else, unless setFlags has
    // 0x4, through a transition when there's one (0x77B000), otherwise at once (0x77BB10).
    void actionSet(u32 actionNumber, u32 setFlags);

    // 0x77BFD0 (ACT_NodeActionSpeedSet): below 0.0001, 0.
    void speedSet(f32 newSpeed);

    // 0x77B180: the current item's node, null when there's none.
    Node* currentItem() const;

    void reset() override;                                      // 0x77BE20: the current item's
    void preUpdate() override;                                  // 0x77BD30
    f32 time() const override;                                  // 0x77B220
    f32 totalPlayTime() override;                               // 0x77B260
    void setRatio(f32 newRatio) override;                       // 0x77C020
    f32 goForward(f32 dt, u32 goFlags) override;                // 0x77B310
    f32 goForwardRatio(f32 dRatio, u32 goFlags) override;       // 0x77B760
    u16 generateEdgeTree() override;                            // 0x77B120

    // 0x77AB30 with the weight visitor (0x77C550): the current item gets the node's share, then
    // every item visits its own
    void weightsVisit() override;

    const LyN::Actions::Action* action = nullptr;  // +0xA0
    u8 curItem = kNoItem;                          // +0xA4, kNoItem (0xFF) none
    u16 number = kNoAction;                        // +0xA6, kNoAction (0xFFFF) none
    u16 next = kNoAction;                          // +0xA8: the action pending after a transition action
    bool isTransition = false;                     // +0xAA: a transition action is playing
    bool finished = false;                         // +0xAB
    f32 speed = 1;                                 // +0xAC
    // (+0xB0, an action number that follows a tree variable (0x77BD30), isn't mirrored: nothing
    // the engine runs sets it)

private:
    void switchTo(u32 actionNumber);                              // 0x77BB10: the items anew, item 0 from 0
    const Transition* transitionTo(u32 actionNumber) const;       // 0x77B000
    void transitionApply(const Transition& transition, u32 actionNumber);  // 0x77C0D0
    void itemEnded();                                             // 0x77AC20
    void nextItem(Node* previous);                                // 0x77AC20's move to the new current item
    NodeBlend* blendInsert(u8 frames);                            // 0x77A440: a blend node above this one
};

}  // namespace LyN::Actions
