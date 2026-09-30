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

size_t GameObject::modifierCount(u32 type) const {
    return size_t(std::count_if(modifiers_.begin(), modifiers_.end(), [&](const auto& m) { return m->type() == type; }));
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
    o->sectoMask = sectoMask;
    o->sectoExceptions = sectoExceptions;
    o->sectors = sectors;
    o->control = control;
    for (const auto& m : modifiers_) o->modifierAdd(m->copy());
    for (const auto& m : o->modifiers_) m->enterWorld();
    for (const auto& m : o->modifiers_) m->init();
    return o;
}

zd_OBJ* GameObject::zd_Duplicate(bool) { return duplicate(); }

void GameObject::zd_MatrixSetM44(const core::Mat4* m) {
    matrix = *m;
    // 0x62F880 -> 0x62F3F0(0): pending flag 2, the object queued for the flush (0x60CEB0).
    // [I] The DYN's own moves of its owner (dyn::Dyn::apply) don't note a change here; only
    // objects with lights react to one yet.
    if (inWorld_) world_.changed(*this, 2);
}

void GameObject::zd_ControlRenderSet(bool render) {
    // 0x710F60 -> 0x63E620: control bit 0x20 set or cleared, then 0x632D10: bit 0x40 follows it
    // (and the fathers' render bits, which these objects don't have); when 0x40 changes, 0x630B40
    // runs 0x63DB30(1) at once.
    control = render ? (control | kControlRender) : (control & ~kControlRender);
    const u32 before = control;
    control = (control & kControlRender) ? (control | kControlRendered) : (control & ~kControlRendered);
    if ((before & kControlRendered) != (control & kControlRendered)) stateChange(1);
}

void GameObject::stateChange(u32 changes) {
    // 0x63DB30, for an object in the world (+0x18 & 0x400000) or with change flag 0x200
    if (!inWorld_ && !(changes & 0x200)) return;
    if (changes & 1) {
        // Its lights and visuals show when it's asked to render (control 0x20, or the global
        // show-all bit, DAT_00D32724 +8 & 4) and nothing hides it: the hide-all bits (+0x18 &
        // 0xC000, 0x6B3310), control flag 0x1000 (which moves the visuals bit to 0x800000), a
        // father or group that doesn't show them, its world's flag 1. None of those is set on the
        // objects here. [I] The show-all bit is taken as clear.
        const bool shows = (control & kControlRender) != 0;
        flags = shows ? (flags | kFlagLights | kFlagVisuals) : (flags & ~(kFlagLights | kFlagVisuals));
    }
    for (const auto& m : modifiers_) m->stateChange(changes);
    // (flag 4: the object's bounding volume from its modifiers', vt+0x4C; not needed yet)
}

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
