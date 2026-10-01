#include "obj/game_object.h"

#include <algorithm>
#include <cmath>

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
        if (!m->applied()) continue;  // 0x63D530: the modifiers with apply flag 2
        m->apply(dt);
        m->callbacksRun(ai::kCallbackAfterApply);
    }
}

GameObject* GameObject::duplicate() {
    GameObject* o = world_.add(std::make_unique<GameObject>(world_, key_, true));
    o->matrix = matrix;
    o->initMatrix = initMatrix;  // [I] the block's initial copy (+0x90) taken as copied with it
    o->duplicated = true;        // 0x633320 with OBJ_Duplicate's flag 1: +0x18 | 0x10000000
    o->applyRank = applyRank;
    o->renderRank = renderRank;
    o->customBits = customBits;
    o->dynamicState = dynamicState;
    o->sectoMask = sectoMask;
    o->sectoExceptions = sectoExceptions;
    o->sectors = sectors;
    o->control = control;
    for (const auto& m : modifiers_) o->modifierAdd(m->copy());
    for (const auto& m : o->modifiers_) m->enterWorld();
    for (const auto& m : o->modifiers_) m->init();
    // OBJ_Duplicate (0x6CE3F0): the copy (0x633320, which leaves +0x18's 0x100 and 0x200 clear:
    // no table link), then the initialisation of the objects made since (0x632560 -> 0x632250),
    // which queues every change flag but 0x80 for the flush (+0x6C)
    world_.changed(*o, kInitChanges);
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

void GameObject::zd_PosSet(const core::Vec3* p) {
    // 0x710F40 -> zd_OBJ_SetPosition(p, 1, 1). [I] Its flags' other work (the hierarchy, the DYN's
    // flag) isn't mirrored: the change is noted as a matrix set's.
    core::Mat4 m = matrix;
    m.at(0, 3) = p->x;
    m.at(1, 3) = p->y;
    m.at(2, 3) = p->z;
    zd_MatrixSetM44(&m);
}

void GameObject::zd_SightBankingSet(const core::Vec3* sight, const core::Vec3* banking) {
    // 0x710F90: 0xB63050 builds the rotation, 0x62FA40 sets it (the position kept)
    auto normalize = [](core::Vec3 v) {  // 0x498B70
        const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        return l > 0.0f ? v * (1.0f / l) : v;
    };
    auto cross = [](core::Vec3 a, core::Vec3 b) {  // 0x498B10
        return core::Vec3{a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
    };
    const core::Vec3 y = normalize(*sight);
    core::Vec3 z = normalize(*banking);
    core::Vec3 x = cross(y, z);
    if (std::fabs(x.x) <= 1e-7f && std::fabs(x.y) <= 1e-7f && std::fabs(x.z) <= 1e-7f) {  // 0x498CB0
        z.y = z.y + 1.0f;
        x = cross(y, z);
    }
    x = normalize(x);  // 0x498C00
    z = cross(x, y);
    core::Mat4 m = matrix;
    const core::Vec3 axes[3] = {x, y, z};
    for (int c = 0; c < 3; c++) {
        m.at(0, c) = axes[c].x;
        m.at(1, c) = axes[c].y;
        m.at(2, c) = axes[c].z;
    }
    zd_MatrixSetM44(&m);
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

void GameObject::zd_ControlApplySet(bool apply) {
    // 0x6CD450 -> 0x632BA0 when bit 8 changes: 0x400 follows it (and the fathers', which these
    // objects don't have); when 0x400 changes, 0x630A10(0x400, 0) hands each applied modifier
    // (+0xC & 2) the change (vt+0x9C: the zones', 0x75CA50). ([I] Its event and the modifiers'
    // vt+0xA4 aren't mirrored.)
    const u32 before = control;
    control = apply ? (control | kControlApply) : (control & ~kControlApply);
    if (before == control) return;
    control = (control & kControlApply) ? (control | kControlApplied) : (control & ~kControlApplied);
    if ((before & kControlApplied) == (control & kControlApplied)) return;
    const bool applies = (control & kControlApplied) != 0;
    for (const auto& m : modifiers_)
        if (m->applied()) m->zd_ApplyChanged(applies, false);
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

void GameObject::zd_ControlSet(u32 set, u32 clear) {
    // 0x6CD790
    const u32 before = control;
    control = (control & ~clear) | set;
    // 0x632BA0: 0x400 follows 0x8 (no fathers here)
    control = (control & kControlApply) ? (control | kControlApplied) : (control & ~kControlApplied);
    if ((before & kControlApplied) != (control & kControlApplied))
        for (const auto& m : modifiers_)
            if (m->applied()) m->zd_ApplyChanged((control & kControlApplied) != 0, false);
    // 0x632D10: 0x40 follows 0x20; a change runs 0x63DB30(1)
    control = (control & kControlRender) ? (control | kControlRendered) : (control & ~kControlRendered);
    if ((before & kControlRendered) != (control & kControlRendered)) stateChange(1);
}

void GameObject::zd_MdfMerge(zd_OBJ* from, i32 type, i32 id) {
    const Modifier* src = from ? GameObject::from(from)->modifierById(u32(type), id) : nullptr;
    if (!src) return;
    std::unique_ptr<Modifier> m = src->copy();
    Modifier* added = m.get();
    modifierAdd(std::move(m));
    if (inWorld_) added->enterWorld();
}

zd_OBJRef* GameObject::ref() {
    if (!ref_) ref_ = world_.refMake(*this);
    return reinterpret_cast<zd_OBJRef*>(ref_);
}

GameObject* GameObject::resolve(zd_OBJRef* ref) {
    return ref ? reinterpret_cast<ObjectRef*>(ref)->object : nullptr;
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
