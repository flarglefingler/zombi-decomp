// NodeAction: the action node (type 2) of an action tree (docs/formats/animation.md 3.3, 3.4).
// It plays one action of the kit item after item (one item node per item), loops on the action's
// loop item and changes action: at once (switchTo), or through a transition that moves the old
// action's state to a new action node and puts a blend node above the two (transitionApply).
// Built with -ffp-contract=off like the other node files.

#include "Actions/Tree/NodeAction.h"

#include "Actions/Action.h"
#include "Actions/Tree/NodeBlend.h"
#include "Actions/Tree/Tree.h"

namespace LyN::Actions {

namespace {

// The transition fallback of an item: any action that has no transition of its own (0xFFFE, 0x77B000)
constexpr u16 kFallbackTransition = 0xFFFE;

// A transition from any action, looked up in the new action's item 0 (0xFFFF, 0x77B000)
constexpr u16 kTransitionFromAny = 0xFFFF;

// actionSet's flags (0x77BE50): 0x4 plays the action at once, without looking for a transition
constexpr u32 kSetFlagNoTransition = 4;

// Transition::flags (0x77C0D0): 0x20 the new action starts at ratio 1 − the old one's
constexpr i32 kTransitionMirrorRatio = 0x20;

// The crossfade length unit of Transition::blendFrames and Item::blendFrames: 1/60 s
// (0.016666668f; docs/formats/animation.md 3.4)
constexpr f32 kSecondsPerBlendFrame = 0.016666668f;

// A speed below this one is 0 (0x77BFD0), and a leftover time below it is dropped (0x77B310)
constexpr f32 kMinimumSpeed = 0.0001f;
constexpr f32 kLeftoverFloor = 0.0001f;

}  // namespace

Node* NodeAction::currentItem() const {
    // 0x77B180
    return (curItem == kNoItem || curItem >= children.size()) ? nullptr : children[curItem];
}

void NodeAction::switchTo(u32 actionNumber) {
    // 0x77BB10: the item nodes anew, one per item of the action, item 0 from the start
    while (!children.empty()) tree->nodeDelete(children.front());

    const LyN::Actions::Action* newAction = tree->table ? tree->table->actions[actionNumber] : nullptr;
    if (newAction)
        for (const LyN::Actions::Item& itemData : newAction->items)
            static_cast<NodeItem*>(tree->nodeAdd(kItem, this))->itemSet(&itemData);

    number = u16(actionNumber);
    action = newAction;
    curItem = newAction && !newAction->items.empty() ? 0 : kNoItem;
    finished = false;
    ratio = 0;

    // The visitor 0xCA7124 tells every anim under the node its action (+0x120)
    actionVisit(number);
    flagsSet(kAllDirty);
}

void NodeAction::weightsVisit() {
    // 0x77C550
    if (Node* item = currentItem()) item->weight = weight;

    Node::weightsVisit();
}

const Transition* NodeAction::transitionTo(u32 actionNumber) const {
    // 0x77B000: in the current item, one to this action, else the fallback (0xFFFE); else in the
    // new action's item 0, one from any action (0xFFFF); else the component's default transition
    // when it has blend frames
    if (number == kNoAction || !action || action->items.empty()) return nullptr;

    if (curItem < action->items.size()) {
        const LyN::Actions::Item& currentItemData = action->items[curItem];
        if (const Transition* transition = currentItemData.transition(u16(actionNumber))) return transition;
        if (const Transition* transition = currentItemData.transition(kFallbackTransition)) return transition;
    }

    const Transition* transition = nullptr;
    const LyN::Actions::Action* destination = tree->table->actions[actionNumber];
    if (destination && !destination->items.empty()) transition = destination->items[0].transition(kTransitionFromAny);
    if (!transition && tree->table->defaultTransition.blendFrames != 0) transition = &tree->table->defaultTransition;

    return transition;
}

void NodeAction::actionSet(u32 actionNumber, u32 setFlags) {
    // 0x77BE50
    if (actionNumber >= kActionSlots || !tree->table || !tree->table->actions[actionNumber]) return;

    speed = 1.0f;
    next = kNoAction;

    const Transition* transition = (setFlags & kSetFlagNoTransition) ? nullptr : transitionTo(actionNumber);
    if (!transition) {
        if ((setFlags & kSetFlagNoTransition) && father && father->type == kBlend) {
            static_cast<NodeBlend*>(father)->r = 1.0f;
        }

        isTransition = false;
        switchTo(actionNumber);

        if (father && father->type == kBlend && (static_cast<NodeBlend*>(father)->blendFlags & NodeBlend::kInStep))
            setRatio(father->ratio);

        // 0x77BE50's end: the weight visitor (0xC9DC70) hands the node's share to its new item at once
        weightsVisit();
    } else {
        transitionApply(*transition, actionNumber);
    }
}

void NodeAction::transitionApply(const Transition& transition, u32 actionNumber) {
    // 0x77C0D0
    u32 target = actionNumber;
    if (transition.transAction == kNoAction) {
        next = kNoAction;
        isTransition = false;
    } else {
        next = u16(actionNumber);
        isTransition = true;
        target = transition.transAction;
    }

    if (transition.blendFrames == 0) {
        const f32 previousRatio = ratio;
        switchTo(target);
        if (transition.flags & kTransitionMirrorRatio) setRatio(1.0f - previousRatio);

        return;
    }

    // The old action's state moves to a new action node, which takes this one's place
    auto* oldNode = static_cast<NodeAction*>(tree->nodeMake(kAction));
    oldNode->action = action;
    oldNode->curItem = curItem;
    oldNode->number = number;
    oldNode->next = kNoAction;
    oldNode->isTransition = false;
    oldNode->finished = finished;
    oldNode->speed = speed;
    oldNode->ratio = ratio;

    while (!children.empty()) children.front()->fatherSet(oldNode);

    if (father) {
        oldNode->father = father;
        father->children[size_t(father->childIndex(this))] = oldNode;
    }

    father = nullptr;
    switchTo(target);

    // Above the old side, the blends of earlier transitions still running
    Node* oldTop = oldNode;
    Node* topFather = oldNode->father;
    while (topFather && topFather->type == kBlend) {
        oldTop = topFather;
        topFather = topFather->father;
    }

    auto* blend = static_cast<NodeBlend*>(tree->nodeMake(kBlend));
    blend->duration = f32(transition.blendFrames) * kSecondsPerBlendFrame;

    // The transition's bits 0, 1, 2 are the blend's flags (in step, old frozen, new frozen)
    blend->blendFlags = (transition.flags & NodeBlend::kInStep) | (transition.flags & NodeBlend::kOldFrozen) |
                        (transition.flags & NodeBlend::kNewFrozen);
    fatherSet(blend);  // child 0: this node, the new action

    if (!(blend->blendFlags & NodeBlend::kInStep)) {
        if (transition.flags & kTransitionMirrorRatio) oldNode->setRatio(1.0f - oldTop->ratio);
    } else {
        blend->setRatio(oldTop->ratio);
    }

    oldTop->father = nullptr;
    oldTop->fatherSet(blend);  // child 1: the old side

    if (!topFather) {
        tree->root = blend;
    } else {
        topFather->children[size_t(topFather->childIndex(oldTop))] = blend;
        blend->father = topFather;
    }

    blend->weight = oldTop->weight;
}

NodeBlend* NodeAction::blendInsert(u8 frames) {
    // 0x77A440: a blend node takes this node's place, this one its child
    auto* blend = static_cast<NodeBlend*>(tree->nodeMake(kBlend));
    blend->father = father;
    if (!father) tree->root = blend;

    blend->r = 0;
    blend->duration = f32(frames) * kSecondsPerBlendFrame;
    blend->ratio = ratio;
    if (father) father->children[size_t(father->childIndex(this))] = blend;

    father = nullptr;
    fatherSet(blend);

    return blend;
}

void NodeAction::nextItem(Node* previous) {
    // 0x77AC20's second half, with curItem already moved: a crossfade from the previous item when
    // it has blend frames (the old item frozen at its end), then the new item from the start
    while (previous && previous->type == kBlend) previous = previous->children.front();

    Node* item = currentItem();
    const LyN::Actions::Item* prevItem = previous ? static_cast<NodeItem*>(previous)->item : nullptr;
    if (prevItem && prevItem->blendFrames != 0) {
        NodeBlend* blend = blendInsert(prevItem->blendFrames);
        blend->blendFlags = NodeBlend::kOldFrozen;

        auto* frozen = static_cast<NodeItem*>(tree->nodeAdd(kItem, blend));
        frozen->itemSet(prevItem);
        frozen->setRatio(1.0f);
    }

    flagsSet(kAllDirty);
    if (item) item->reset();
}

void NodeAction::itemEnded() {
    // 0x77AC20
    if (curItem + 1u == action->items.size()) {
        if (next == kNoAction) {
            if (action->loopItem == kNoItem) {
                finished = true;
            } else if (action->loopItem == curItem) {
                reset();  // vt+0x08: the item again from the start
            } else {
                Node* previous = currentItem();
                curItem = action->loopItem;
                nextItem(previous);
            }
        } else {
            finished = true;
            actionSet(next, kSetFlagNoTransition);
        }
    } else {
        Node* previous = currentItem();
        curItem = u8(curItem + 1);
        nextItem(previous);
    }
}

void NodeAction::speedSet(f32 newSpeed) {
    // 0x77BFD0
    speed = newSpeed;
    if (speed <= kMinimumSpeed && speed != kMinimumSpeed) speed = 0.0f;

    flagsSet(kTotalDirty);
}

void NodeAction::reset() {
    if (Node* item = currentItem()) item->reset();
}

void NodeAction::preUpdate() {
    if (Node* item = currentItem()) item->preUpdate();
}

f32 NodeAction::time() const {
    const Node* item = currentItem();

    return item ? item->time() : -1.0f;
}

f32 NodeAction::totalPlayTime() {
    // 0x77B260, kept while kTotalDirty is clear: the item's over the speed
    if (flags & kTotalDirty) {
        if (flags & kFrozen) return -1.0f;

        Node* item = currentItem();
        cachedTotal = item ? item->totalPlayTime() / speed : -1.0f;
    }

    flags &= ~kTotalDirty;

    return cachedTotal;
}

void NodeAction::setRatio(f32 newRatio) {
    // 0x77C020 (the clamp is Node::setRatio's, kept as a nested ternary: the if chain compiles to
    // other instructions there)
    ratio = newRatio - 0.0f < 0.0f ? 0.0f : (1.0f - newRatio < 0.0f ? 1.0f : newRatio);
    finished = false;

    if (Node* item = currentItem()) item->setRatio(ratio);
}

f32 NodeAction::goForward(f32 dt, u32 goFlags) {
    // 0x77B310: the current item by dt × speed; when it ends (a leftover), the next item, the loop
    // or the pending action takes the rest in the same frame. When that put a blend above this node,
    // the blend goes forward with the rest instead. The magic box: each advance of an item composed
    // in (a finished action leaves the identity). It ends with the weight visitor (0xC9DC70).
    mb = Gear::Mat4{};
    if (frozenFor(goFlags) || curItem == kNoItem) return 0.0f;

    Node* oldFather = father;
    const f32 playSpeed = speed;
    f32 remaining = dt * playSpeed;
    Node* item = currentItem();

    while (item && remaining != 0.0f && !finished) {
        remaining = item->goForward(remaining, goFlags);
        magicBoxCompose(mb, item->mb);
        if (remaining == 0.0f) break;

        ratio = 1.0f;
        itemEnded();

        if (father != oldFather) {
            f32 leftover = dt;
            if (remaining != 0.0f && playSpeed != 0.0f) {
                leftover = remaining / playSpeed;
                if (leftover < kLeftoverFloor) leftover = 0.0f;
            }

            leftover = father->goForward(leftover, goFlags);
            magicBoxCompose(mb, item->mb);  // the same (old) item again

            return leftover;
        }

        item = currentItem();
    }

    f32 leftover = 0.0f;
    if (remaining != 0.0f && playSpeed != 0.0f) {
        leftover = remaining / playSpeed;
        if (leftover < kLeftoverFloor) leftover = 0.0f;
    }

    ratio = item ? item->ratio : -1.0f;

    // 0x77B310's end, with an item: the weight visitor (0xC9DC70) hands the node's share down again, to the item the
    // advance ended on
    if (curItem != kNoItem) weightsVisit();

    return leftover;
}

f32 NodeAction::goForwardRatio(f32 dRatio, u32 goFlags) {
    // 0x77B760
    mb = Gear::Mat4{};
    if (frozenFor(goFlags) || curItem == kNoItem) return 0.0f;

    Node* oldFather = father;
    f32 remaining = dRatio;
    Node* item = currentItem();

    while (item && remaining != 0.0f && !finished) {
        remaining = remaining < 0.0f ? 0.0f : remaining;
        remaining = item->goForwardRatio(remaining, goFlags);
        magicBoxCompose(mb, item->mb);
        if (remaining == 0.0f) break;

        ratio = 1.0f;
        itemEnded();

        if (father != oldFather) {
            remaining = father->goForwardRatio(remaining, goFlags);
            magicBoxCompose(mb, item->mb);

            return remaining;
        }

        item = currentItem();
    }

    ratio = item ? item->ratio : -1.0f;

    return remaining;
}

u16 NodeAction::generateEdgeTree() {
    // 0x77B120
    if (number == kNoAction || curItem == kNoItem) return 0;

    Node* item = currentItem();

    return item ? item->generateEdgeTree() : 0;
}

}  // namespace LyN::Actions
