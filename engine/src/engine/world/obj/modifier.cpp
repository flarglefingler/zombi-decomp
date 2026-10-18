#include "obj/modifier.h"

namespace obj {

void Modifier::callbackAdd(u32 id, Modifier* aiModifier, ai::ModifierCallback callback) {
    callbacks_.push_back({id, aiModifier, callback});
}

void Modifier::callbackRemove(u32 id, Modifier* aiModifier, ai::ModifierCallback callback) {
    std::erase_if(callbacks_, [&](const Callback& c) {
        return c.id == id && c.aiModifier == aiModifier && c.callback == callback;
    });
}

void Modifier::callbacksRun(u32 id) const {
    const auto callbacks = callbacks_;  // a callback may remove its own registration
    for (const Callback& c : callbacks)
        if (c.id == id && c.aiModifier)
            if (ai::Model* m = c.aiModifier->model()) c.callback(m);
}

}  // namespace obj
