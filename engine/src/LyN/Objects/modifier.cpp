#include "Objects/modifier.h"

#include "Gear/Core/InlineVec.h"

namespace LyN::Objects {

void Modifier::callbackAdd(u32 id, Modifier* aiModifier, ai::ModifierCallback callback) {
    callbacks_.push_back({id, aiModifier, callback});
}

void Modifier::callbackRemove(u32 id, Modifier* aiModifier, ai::ModifierCallback callback) {
    std::erase_if(callbacks_, [&](const Callback& c) {
        return c.id == id && c.aiModifier == aiModifier && c.callback == callback;
    });
}

void Modifier::callbacksRun(u32 id) const {
    // A callback may remove its own registration (or add one, which moves the list): the entries of
    // `id` as they are now are the ones that run, in order. Kept on the stack (a modifier has a few).
    struct Entry {
        Modifier* aiModifier;
        ai::ModifierCallback callback;
    };

    Gear::InlineVec<Entry, 8> run;
    for (const Callback& c : callbacks_)
        if (c.id == id && c.aiModifier) run.push_back({c.aiModifier, c.callback});
    for (const Entry& c : run)
        if (ai::Model* m = c.aiModifier->model()) c.callback(m);
}

}  // namespace LyN::Objects
