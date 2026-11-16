#include "Actions/CurSignals.h"

namespace LyN::Actions {

CurSignal* CurSignals::add(u32 listId, const LyN::EdgeAnimation::Signal* signal) {
    // 0x786D30: the list (0x787100), made at the end when missing (0x786E40 -> 0x787820); the
    // signal copied (0x8358D0) with +0x18 = 0, +0x1C = 0, +0x20 = 1, +0x24 = 0xFFFF, +0x28 = −1, at
    // the end of the list (0x838430)
    List* list = nullptr;
    for (List& l : lists_)
        if (l.id == listId) list = &l;
    if (!list) {
        lists_.push_back({listId, {}});
        list = &lists_.back();
    }

    auto s = std::make_unique<CurSignal>();
    s->signal = signal;
    CurSignal* p = s.get();
    list->signals.push_back(std::move(s));

    return p;
}

const std::vector<std::unique_ptr<CurSignal>>* CurSignals::list(u32 listId) const {
    // 0x787100: the first list with that id
    for (const List& l : lists_)
        if (l.id == listId) return &l.signals;
    return nullptr;
}

void CurSignals::prepare() {
    // 0x7878D0: each list through 0x8385F0; an empty list takes the last one's place (which is
    // looked at next), and the tail is erased (0x786F20)
    size_t end = lists_.size();
    for (size_t i = 0; i < end;) {
        // 0x8385F0: each signal's weight 0; one that ended is deleted, the last in its place (looked
        // at next), the tail erased (0x838450)
        std::vector<std::unique_ptr<CurSignal>>& v = lists_[i].signals;
        size_t n = v.size();
        for (size_t k = 0; k < n;) {
            v[k]->weight = 0;
            if (!(v[k]->flags & CurSignal::kOut)) {
                k++;
                continue;
            }

            if (k != n - 1) v[k] = std::move(v[n - 1]);
            n--;
        }

        v.resize(n);
        if (!v.empty()) {
            i++;
            continue;
        }

        if (i != end - 1) lists_[i] = std::move(lists_[end - 1]);
        end--;
    }

    lists_.resize(end);
}

}  // namespace LyN::Actions
