#include "obj/modifier.h"

namespace obj {

void Modifier::callbackAdd(u32 id, Modifier* aiModifier, ai::ModifierCallback callback) {
    callbacks_.push_back({id, aiModifier, callback});
}

void Modifier::callbacksRun(u32 id) const {
    for (const Callback& c : callbacks_)
        if (c.id == id && c.aiModifier)
            if (ai::Model* m = c.aiModifier->model()) c.callback(m);
}

}  // namespace obj
