#include "wor/world_callbacks.h"

#include "obj/modifier.h"

namespace wor {

void WorldCallbacks::add(obj::Modifier* aiModifier, u32 list, u32 event, ai::ModifierCallback callback) {
    // 0x60C860: a record pushed at the head of the list
    if (list >= 64 || !aiModifier || !callback) return;
    lists_[list].insert(lists_[list].begin(), {event, aiModifier, callback});
}

void WorldCallbacks::run(u32 event) const {
    // 0x6056B0; each record's function (0x706220) calls the class's callback on the modifier's
    // instance
    for (const std::vector<Callback>& list : lists_)
        for (const Callback& c : list)
            if (c.event == event)
                if (ai::Model* m = c.aiModifier->model()) c.callback(m);
}

}  // namespace wor
