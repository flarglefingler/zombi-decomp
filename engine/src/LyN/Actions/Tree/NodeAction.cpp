#include "Actions/Tree/NodeAction.h"

#include "Actions/ActionKit.h"
#include "Actions/MagicBox.h"
#include "Actions/Tree/NodeBlend.h"
#include "Actions/Tree/NodeItem.h"
#include "Actions/Tree/Tree.h"

namespace LyN::Actions {

Node* NodeAction::currentItem() const {
    // 0x77B180
    return curItem == 0xFF || curItem >= children.size() ? nullptr : children[curItem];
}

void NodeAction::switchTo(u32 a) {
    // 0x77BB10: the item nodes anew, one per item of the action, item 0 from the start
    while (!children.empty()) tree->nodeDelete(children.front());
    const LyN::Actions::Action* act = tree->table ? tree->table->actions[a] : nullptr;
    if (act)
        for (const LyN::Actions::Item& it : act->items)
            static_cast<NodeItem*>(tree->nodeAdd(kItem, this))->itemSet(&it);
    number = u16(a);
    action = act;
    curItem = act && !act->items.empty() ? 0 : 0xFF;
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

const Transition* NodeAction::transitionTo(u32 a) const {
    // 0x77B000: in the current item, one to this action, else the fallback (0xFFFE); else in the
    // new action's item 0, one from any action (0xFFFF); else the component's default transition
    // when it has blend frames
    if (number == 0xFFFF || !action || action->items.empty()) return nullptr;
    if (curItem < action->items.size()) {
        const LyN::Actions::Item& it = action->items[curItem];
        if (const Transition* t = it.transition(u16(a))) return t;
        if (const Transition* t = it.transition(0xFFFE)) return t;
    }

    const Transition* t = nullptr;
    const LyN::Actions::Action* dest = tree->table->actions[a];
    if (dest && !dest->items.empty()) t = dest->items[0].transition(0xFFFF);
    if (!t && tree->table->defaultTransition.blendFrames != 0) t = &tree->table->defaultTransition;

    return t;
}

void NodeAction::actionSet(u32 a, u32 setFlags) {
    // 0x77BE50
    if (a >= kActionSlots || !tree->table || !tree->table->actions[a]) return;
    speed = 1.0f;
    next = 0xFFFF;
    const Transition* t = (setFlags & 4) ? nullptr : transitionTo(a);
    if (!t) {
        if ((setFlags & 4) && father && father->type == kBlend) static_cast<NodeBlend*>(father)->r = 1.0f;
        isTransition = false;
        switchTo(a);
        if (father && father->type == kBlend && (static_cast<NodeBlend*>(father)->blendFlags & NodeBlend::kInStep))
            setRatio(father->ratio);
    } else {
        transitionApply(*t, a);
    }
}

void NodeAction::transitionApply(const Transition& t, u32 a) {
    // 0x77C0D0
    u32 target = a;
    if (t.transAction == 0xFFFF) {
        next = 0xFFFF;
        isTransition = false;
    } else {
        next = u16(a);
        isTransition = true;
        target = t.transAction;
    }

    if (t.blendFrames == 0) {
        const f32 old = ratio;
        switchTo(target);
        if (t.flags & 0x20) setRatio(1.0f - old);
        return;
    }

    // The old action's state moves to a new action node, which takes this one's place
    auto* old = static_cast<NodeAction*>(tree->nodeMake(kAction));
    old->action = action;
    old->curItem = curItem;
    old->number = number;
    old->next = 0xFFFF;
    old->isTransition = false;
    old->finished = finished;
    old->speed = speed;
    old->ratio = ratio;
    while (!children.empty()) children.front()->fatherSet(old);
    if (father) {
        old->father = father;
        father->children[size_t(father->childIndex(this))] = old;
    }

    father = nullptr;
    switchTo(target);

    // Above the old side, the blends of earlier transitions still running
    Node* top = old;
    Node* p = old->father;
    while (p && p->type == kBlend) {
        top = p;
        p = p->father;
    }

    auto* blend = static_cast<NodeBlend*>(tree->nodeMake(kBlend));
    blend->duration = f32(t.blendFrames) * 0.016666668f;
    blend->blendFlags = (t.flags & 1) | (t.flags & 2) | (t.flags & 4);
    fatherSet(blend);  // child 0: this node, the new action
    if (!(blend->blendFlags & NodeBlend::kInStep)) {
        if (t.flags & 0x20) old->setRatio(1.0f - top->ratio);
    } else {
        blend->setRatio(top->ratio);
    }

    top->father = nullptr;
    top->fatherSet(blend);  // child 1: the old side
    if (!p) {
        tree->root = blend;
    } else {
        p->children[size_t(p->childIndex(top))] = blend;
        blend->father = p;
    }

    blend->weight = top->weight;
}

NodeBlend* NodeAction::blendInsert(u8 frames) {
    // 0x77A440: a blend node takes this node's place, this one its child
    auto* b = static_cast<NodeBlend*>(tree->nodeMake(kBlend));
    b->father = father;
    if (!father) tree->root = b;
    b->r = 0;
    b->duration = f32(frames) * 0.016666668f;
    b->ratio = ratio;
    if (father) father->children[size_t(father->childIndex(this))] = b;
    father = nullptr;
    fatherSet(b);

    return b;
}

void NodeAction::nextItem(Node* previous) {
    // 0x77AC20's second half, with curItem already moved: a crossfade from the previous item when
    // it has blend frames (the old item frozen at its end), then the new item from the start
    while (previous && previous->type == kBlend) previous = previous->children.front();
    Node* item = currentItem();
    const LyN::Actions::Item* prevItem = previous ? static_cast<NodeItem*>(previous)->item : nullptr;
    if (prevItem && prevItem->blendFrames != 0) {
        NodeBlend* b = blendInsert(prevItem->blendFrames);
        b->blendFlags = NodeBlend::kOldFrozen;
        auto* frozen = static_cast<NodeItem*>(tree->nodeAdd(kItem, b));
        frozen->itemSet(prevItem);
        frozen->setRatio(1.0f);
    }

    flagsSet(kAllDirty);
    if (item) item->reset();
}

void NodeAction::itemEnded() {
    // 0x77AC20
    if (curItem + 1u == action->items.size()) {
        if (next == 0xFFFF) {
            if (action->loopItem == 0xFF) {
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
            actionSet(next, 4);
        }
    } else {
        Node* previous = currentItem();
        curItem = u8(curItem + 1);
        nextItem(previous);
    }
}

void NodeAction::speedSet(f32 s) {
    // 0x77BFD0
    speed = s;
    if (speed <= 0.0001f && speed != 0.0001f) speed = 0.0f;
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

void NodeAction::setRatio(f32 r) {
    // 0x77C020
    ratio = r - 0.0f < 0.0f ? 0.0f : (1.0f - r < 0.0f ? 1.0f : r);
    finished = false;
    if (Node* item = currentItem()) item->setRatio(ratio);
}

f32 NodeAction::goForward(f32 dt, u32 goFlags) {
    // 0x77B310: the current item by dt × speed; when it ends (a leftover), the next item, the loop
    // or the pending action takes the rest in the same frame. When that put a blend above this node,
    // the blend goes forward with the rest instead. The magic box: each advance of an item composed
    // in (a finished action leaves the identity). (The weight visitor it then runs, 0xC9DC70, isn't
    // mirrored: the next apply's weights pass hands the same shares before anything reads them.)
    mb = Gear::Mat4{};
    if (frozenFor(goFlags) || curItem == 0xFF) return 0.0f;
    Node* oldFather = father;
    const f32 k = speed;
    f32 d = dt * k;
    Node* item = currentItem();
    while (item && d != 0.0f && !finished) {
        d = item->goForward(d, goFlags);
        magicBoxCompose(mb, item->mb);
        if (d == 0.0f) break;
        ratio = 1.0f;
        itemEnded();
        if (father != oldFather) {
            f32 c = dt;
            if (d != 0.0f && k != 0.0f) {
                c = d / k;
                if (c < 0.0001f) c = 0.0f;
            }

            c = father->goForward(c, goFlags);
            magicBoxCompose(mb, item->mb);  // the same (old) item again
            return c;
        }

        item = currentItem();
    }

    f32 c = 0.0f;
    if (d != 0.0f && k != 0.0f) {
        c = d / k;
        if (c < 0.0001f) c = 0.0f;
    }

    ratio = item ? item->ratio : -1.0f;
    return c;
}

f32 NodeAction::goForwardRatio(f32 dRatio, u32 goFlags) {
    // 0x77B760
    mb = Gear::Mat4{};
    if (frozenFor(goFlags) || curItem == 0xFF) return 0.0f;
    Node* oldFather = father;
    f32 c = dRatio;
    Node* item = currentItem();
    while (item && c != 0.0f && !finished) {
        c = c < 0.0f ? 0.0f : c;
        c = item->goForwardRatio(c, goFlags);
        magicBoxCompose(mb, item->mb);
        if (c == 0.0f) break;
        ratio = 1.0f;
        itemEnded();
        if (father != oldFather) {
            c = father->goForwardRatio(c, goFlags);
            magicBoxCompose(mb, item->mb);
            return c;
        }

        item = currentItem();
    }

    ratio = item ? item->ratio : -1.0f;
    return c;
}

u16 NodeAction::generateEdgeTree() {
    // 0x77B120
    if (number == 0xFFFF || curItem == 0xFF) return 0;
    Node* item = currentItem();
    return item ? item->generateEdgeTree() : 0;
}

}  // namespace LyN::Actions
