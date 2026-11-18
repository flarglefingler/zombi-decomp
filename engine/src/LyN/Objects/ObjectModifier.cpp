#include "Objects/ObjectModifier.h"

#include "Gear/InlineVec.h"

// ObjectModifier (source): the parts of Objects/ObjectModifier.h that aren't inline, in two parts.
//   Modifier           the callbacks the AI hooks on a modifier: add, remove, and run those of one id (in order)
//   readModifierHeader the header a modifier file starts with (0x6ECC80), in its new and its old form
// Was: modifier.cpp (the callbacks) and modifier_header.cpp (readModifierHeader).

namespace LyN::Objects {

namespace {

// The old header's escape (0x6ECC80): a type of 0xFFFF is followed by the type, the ID and the modifier version
constexpr u16 kModifierTypeEscape = 0xFFFF;

}  // namespace

void Modifier::callbackAdd(u32 id, Modifier* aiModifier, ai::ModifierCallback callback) {
    callbacks_.push_back({id, aiModifier, callback});
}

void Modifier::callbackRemove(u32 id, Modifier* aiModifier, ai::ModifierCallback callback) {
    std::erase_if(callbacks_, [&](const Callback& hooked) {
        return hooked.id == id && hooked.aiModifier == aiModifier && hooked.callback == callback;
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
    for (const Callback& hooked : callbacks_)
        if (hooked.id == id && hooked.aiModifier) run.push_back({hooked.aiModifier, hooked.callback});
    for (const Entry& entry : run)
        if (ai::Model* model = entry.aiModifier->model()) entry.callback(model);
}

ModifierHeader readModifierHeader(const LyN::Resource::Resource& resource) {
    // 0x6ECC80
    LyN::Resource::Reader reader(resource.data());
    ModifierHeader header;
    const u32 firstWord = reader.readU32();

    if (firstWord == kModifierFileMagic) {
        header.version = reader.readU16();
        if (header.version == kModifierVersionWithPadding) reader.skip(kModifierVersionPaddingBytes);
        header.flags = reader.readU32();
        header.type = reader.readU16();
        header.id = reader.readU16();
    } else {
        // The old header: flags, version, type; a type of 0xFFFF is followed by the type, the ID
        // and the modifier version, otherwise the ID is 0
        header.flags = firstWord;
        reader.readU16();
        header.type = reader.readU16();
        if (header.type == kModifierTypeEscape) {
            header.type = reader.readU16();
            header.id = reader.readU16();
            header.version = reader.readU16();
        }
    }

    return header;
}

}  // namespace LyN::Objects
