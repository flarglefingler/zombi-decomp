#include "Objects/ObjectModifier.h"

#include "Gear/InlineVec.h"

// ObjectModifier (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   modifier.cpp                      (no class of its own)
//   modifier_header.cpp               (no class of its own)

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

ModifierHeader readModifierHeader(const LyN::Resource::Resource& resource) {
    // 0x6ECC80
    LyN::Resource::Reader r(resource.data());
    ModifierHeader h;
    const u32 first = r.readU32();

    if (first == 0xC0DEC0DEu) {
        h.version = r.readU16();
        if (h.version == 3) r.skip(2);
        h.flags = r.readU32();
        h.type = r.readU16();
        h.id = r.readU16();
    } else {
        // The old header: flags, version, type; a type of 0xFFFF is followed by the type, the ID
        // and the modifier version, otherwise the ID is 0
        h.flags = first;
        r.readU16();
        h.type = r.readU16();
        if (h.type == 0xFFFF) {
            h.type = r.readU16();
            h.id = r.readU16();
            h.version = r.readU16();
        }
    }

    return h;
}

}  // namespace LyN::Objects
