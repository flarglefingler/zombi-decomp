#include "Pilot/AstarOpenList.h"

#include "Pilot/AstarNodeHashMap.h"

namespace LyN::Pilot {

namespace {
constexpr u8 kInOpen = 4;
}

i32 AStarOpenList::newSlot() {
    if (free_ != -1) {
        const i32 i = free_;
        free_ = slots_[size_t(i)].next;
        return i;
    }

    slots_.push_back({});
    return i32(slots_.size() - 1);
}

void AStarOpenList::pushFront(AStarNode* node) {
    const i32 i = newSlot();
    slots_[size_t(i)] = {node, head_};
    count_++;
    head_ = i;
}

void AStarOpenList::insertAfter(i32 after, AStarNode* node) {
    const i32 i = newSlot();
    slots_[size_t(i)] = {node, slots_[size_t(after)].next};
    slots_[size_t(after)].next = i;
    count_++;
}

void AStarOpenList::remove(AStarNode* node) {
    i32 prev = head_;
    if (slots_[size_t(prev)].node == node) {
        head_ = slots_[size_t(prev)].next;
        slots_[size_t(prev)].next = free_;
        count_--;
        free_ = prev;

        return;
    }

    for (i32 cur = slots_[size_t(prev)].next; cur >= 0 && size_t(cur) < slots_.size(); cur = slots_[size_t(cur)].next) {
        if (slots_[size_t(cur)].node == node) {
            slots_[size_t(prev)].next = slots_[size_t(cur)].next;
            slots_[size_t(cur)].next = free_;
            count_--;
            free_ = cur;

            return;
        }

        prev = cur;
    }
}

AStarNode* AStarOpenList::pop() {
    const i32 i = head_;
    AStarNode* n = slots_[size_t(i)].node;
    head_ = slots_[size_t(i)].next;
    slots_[size_t(i)].next = free_;
    count_--;
    free_ = i;
    n->flags &= u8(~kInOpen);

    return n;
}

void AStarOpenList::insertSorted(AStarNode* node) {
    if (node->flags & kInOpen) remove(node);
    node->flags |= kInOpen;
    i32 cur = head_;
    if (cur >= 0 && size_t(cur) < slots_.size() && slots_[size_t(cur)].node->f < node->f) {
        for (;;) {
            const i32 next = slots_[size_t(cur)].next;
            if (next == -1) break;
            const AStarNode* n = slots_[size_t(next)].node;
            if (!n || !(n->f < node->f)) break;
            cur = next;
        }

        insertAfter(cur, node);
    } else {
        pushFront(node);
    }
}

void AStarOpenList::pushFrontIfAbsent(AStarNode* node) {
    // 0x436FA0: for a node in the list, the slot it's in and the head are found, and swapped only
    // when exactly one of them is a valid index, which never happens; so it stays
    if (node->flags & kInOpen) return;
    node->flags |= kInOpen;
    pushFront(node);
}

}  // namespace LyN::Pilot
