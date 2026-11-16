#include "World/WorldCallbacks.h"

#include <algorithm>

#include "Objects/GameObject.h"
#include "Objects/modifier.h"

namespace LyN::World {

void WorldCallbacks::add(LyN::Objects::Modifier* aiModifier, u32 list, u32 event, ai::ModifierCallback callback) {
    // 0x60C860: a record pushed at the head of the list
    if (list >= 64 || !aiModifier || !callback) return;
    lists_[list].insert(lists_[list].begin(), {event, aiModifier, callback});
}

void WorldCallbacks::remove(const LyN::Objects::Modifier* aiModifier) {
    // 0x6059A0
    for (std::vector<Callback>& list : lists_)
        list.erase(
            std::remove_if(list.begin(), list.end(), [&](const Callback& c) { return c.aiModifier == aiModifier; }),
            list.end());
}

void WorldCallbacks::run(u32 event) const {
    // 0x6056B0; each record's function (0x706220) calls the class's callback on the modifier's
    // instance. For events 1, 2 and 6 only while the modifier applies (+0xC & 2) and (unless its
    // +0xC & 0x40) its object is active (0x602FE0, as the object pass reads it: applied (0x400) and
    // not 0x20000000, every sector taken as active; [I] and not destroyed); +0xC & 0x40 isn't
    // mirrored; a modifier without an object (a world's own) runs
    for (const std::vector<Callback>& list : lists_)
        for (const Callback& c : list) {
            if (c.event != event) continue;
            if (event == 1 || event == 2 || event == 6) {
                if (!c.aiModifier->applied()) continue;
                const LyN::Objects::GameObject* o = c.aiModifier->owner();
                if (o && (!(o->control & LyN::Objects::GameObject::kControlApplied) || (o->control & 0x20000000u) ||
                          o->destroyed))
                    continue;
            }

            if (ai::Model* m = c.aiModifier->model()) c.callback(m);
        }
}

}  // namespace LyN::World
