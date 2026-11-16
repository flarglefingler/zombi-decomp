#include "FIRe/DPSRegistry.h"

#include "FIRe/DisplayList/DisplayObject.h"

namespace LyN::FIRe {

DpsRegistry::~DpsRegistry() {
    for (const auto& e : entries_)
        if (e->object) e->object->dpsUnlink();
}

DpsRegistry::Entry* DpsRegistry::entry(const std::string& name, bool create) {
    for (const auto& e : entries_)
        if (e->name == name) return e.get();
    if (!create) return nullptr;
    entries_.push_back(std::make_unique<Entry>());
    entries_.back()->name = name;

    return entries_.back().get();
}

void DpsRegistry::registerObject(const std::string& name, DisplayObject& object) {
    Entry* e = entry(name, true);
    if (e->object == &object) return;
    if (e->object) e->object->dpsUnlink();  // 0xAD4E00(previous, 0)

    // [I] An object registered under another name before leaves that entry (FIRe's 0xAD4E00
    // only relinks the object, the old entry's +0x18 isn't traced)
    forget(object);
    e->object = &object;
    object.dpsLink(this);
}

void DpsRegistry::forget(DisplayObject& object) {
    for (const auto& e : entries_)
        if (e->object == &object) e->object = nullptr;
}

}  // namespace LyN::FIRe
