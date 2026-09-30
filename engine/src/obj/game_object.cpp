#include "obj/game_object.h"

#include <algorithm>

#include "wor/objects.h"

namespace obj {

Modifier* GameObject::modifier(u32 type, size_t index) const {
    for (const auto& m : modifiers_)
        if (m->type() == type && index-- == 0) return m.get();
    return nullptr;
}

Modifier* GameObject::modifierById(u32 type, i32 id) const {
    for (const auto& m : modifiers_)
        if (m->type() == type && m->id() == id) return m.get();
    return nullptr;
}

void GameObject::modifierInsert(size_t at, std::unique_ptr<Modifier> m) {
    m->owner_ = this;
    modifiers_.insert(modifiers_.begin() + std::min(at, modifiers_.size()), std::move(m));
}

void GameObject::apply(f32 dt) {
    for (const auto& m : modifiers_) {
        m->apply(dt);
        m->callbacksRun(ai::kCallbackAfterApply);
    }
}

GameObject* GameObject::duplicate() {
    GameObject* o = world_.add(std::make_unique<GameObject>(world_, key_, true));
    o->matrix = matrix;
    o->applyRank = applyRank;
    for (const auto& m : modifiers_) o->modifierAdd(m->copy());
    for (const auto& m : o->modifiers_) m->enterWorld();
    for (const auto& m : o->modifiers_) m->init();
    return o;
}

zd_OBJ* GameObject::zd_Duplicate(bool) { return duplicate(); }

void GameObject::zd_MdfCopy(zd_OBJ* from, i32 type, i32 id, i32 at) {
    // 0x631CF0: a copy of the other object's modifier (0x633930: by class and ID), inserted at `at`
    const Modifier* src = from ? GameObject::from(from)->modifierById(u32(type), id) : nullptr;
    if (!src || at < 0) return;
    std::unique_ptr<Modifier> m = src->copy();
    Modifier* added = m.get();
    modifierInsert(size_t(at), std::move(m));
    if (inWorld_) added->enterWorld();
}

void GameObject::zd_Reinit() {
    for (const auto& m : modifiers_) m->init();
}

}  // namespace obj
