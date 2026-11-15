#include "obj/game_object.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "gear/nan_trace.h"
#include "mth/matrix.h"
#include "wor/objects.h"

namespace obj {

GameObject::~GameObject() {
    if (ref_) ref_->object = nullptr;
    for (const auto& m : modifiers_) world_.modifierForget(m.get());
}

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
    return size_t(
        std::count_if(modifiers_.begin(), modifiers_.end(), [&](const auto& m) { return m->type() == type; }));
}

void GameObject::modifierInsert(size_t at, std::unique_ptr<Modifier> m) {
    m->owner_ = this;
    world_.modifierTrack(m.get());
    modifiers_.insert(modifiers_.begin() + std::min(at, modifiers_.size()), std::move(m));
    world_.modifiersChanged();
}

void GameObject::apply(f32 dt) {
    for (const auto& m : modifiers_) {
        if (!m->applied()) continue;  // 0x63D530: the modifiers with apply flag 2
        m->apply(dt);
        m->callbacksRun(ai::kCallbackAfterApply);
    }
}

GameObject* GameObject::duplicate(const core::Mat4* transform) {
    GameObject* o = world_.add(std::make_unique<GameObject>(world_, key_, true));

    // 0x633320 copies the model's +0x18 (the pause bits 0x300000 and the 0xC000 bits among them) and
    // sets the copy's control flag 0x4000000 before its initialisation (0x632250), which then leaves
    // those bits as copied instead of setting them from the world's pauses (add() did)
    o->flags = (o->flags & ~0x30C000u) | (flags & 0x30C000u);
    o->matrix = transform ? *transform : matrix;
    o->scale = scale;  // 0x633320 copies the transform block, including scale.
    o->scaled = scaled;
    o->initMatrix = initMatrix;  // [I] the block's initial copy (+0x90) taken as copied with it
    o->duplicated = true;        // 0x633320 with OBJ_Duplicate's flag 1: +0x18 | 0x10000000
    o->applyRank = applyRank;
    o->renderRank = renderRank;
    o->customBitsInit = customBitsInit;  // (the block's +0x1C copied)
    o->customBits = customBitsInit;      // its initialisation's (0x632250: +0x20 = +0x1C)
    o->dynamicState = dynamicState;
    o->sectoMask = sectoMask;
    o->sectoExceptions = sectoExceptions;

    // The initialisation (0x632250) starts it in sector 0 (+0x3C zeroed, +0x4C = 1: 0x6323DD,
    // 0x632400) until the flush places it; a table's shape objects made before then (its outfit,
    // tbl::Modifier::objectCopy) take that
    o->sectors = k3d::SectorList{};
    o->control = control;

    // The copy's initialisation (0x632560 -> 0x632250) ends its control flags' set-up with
    // 0x632D10: its rendered bit (0x40) from its own render bit (0x20), whatever the model's said
    o->zd_RenderedUpdate();
    for (const auto& m : modifiers_) o->modifierAdd(m->copy());
    for (const auto& m : o->modifiers_) m->enterWorld();

    // OBJ_Duplicate (0x6CE3F0): the copy (0x633320, which leaves +0x18's 0x100 and 0x200 clear:
    // no table link), then the initialisation of the objects made since (0x632560 -> 0x632250),
    // which queues every change flag but 0x80 for the flush (+0x6C) before its modifiers' init
    // (vt+0x1C): the object is flushed before the objects its init makes (a table's shape
    // objects, whose lights and visuals read their owner's, 0x63DB30)
    world_.changed(*o, kInitChanges);
    for (const auto& m : o->modifiers_) m->init();

    return o;
}

zd_OBJ* GameObject::zd_Duplicate(bool) { return duplicate(); }

void GameObject::zd_MatrixSetM44(const core::Mat4* m) {
    // 0x710F00 -> 0x62F880(1, 1) -> 0x62EC80: retain an explicit world move in father space.
    zd_HierarchyMatrixSet(*m);
    if (father && (hierarchyFlags & 0x10000) == 0) hierarchyLocal = mth::mul(matrix, mth::invertAffine(father->matrix));
}

void GameObject::zd_HierarchyMatrixSet(const core::Mat4& world) {
    core::nanTraceCheck("GameObject matrix", world.m, 16);
    matrix = world;

    // 0x62F880 -> 0x62F3F0(0): pending flag 2, the object queued for the flush (0x60CEB0).
    if (inWorld_) world_.changed(*this, 2);

    // 0x62F880's last argument (vt+0x40 0x710F00, zd_OBJ_SetPosition and 0x62FA40 pass 1) ->
    // 0x62F250(1): each child's block out of date (+0x18 | 0x8000000) and its matrix change
    // queued (0x62F3F0(0)), down the hierarchy. The flush's reads bring it up to date from its
    // father's as he is then (a PAR modifier's 0x7E9C00 -> 0x849990 -> 0x62F340 -> 0x62EB80), so
    // an effect on the camera (rank 50) takes this frame's view whatever its own rank.
    // [I] Placed here at once, local × father, rather than when read: the same matrix while the
    // father moves only through these sets (the pass still places a child before its apply)
    for (GameObject* c : children) {
        if (c->destroyed) continue;
        const core::Mat4 cm = mth::mul(c->hierarchyLocal, matrix);
        c->zd_HierarchyMatrixSet(cm);
    }
}

void GameObject::zd_FatherSet(GameObject* f) {
    // 0x62F1D0
    if (father)
        father->children.erase(std::remove(father->children.begin(), father->children.end(), this),
                               father->children.end());
    father = f;
    if (f) f->children.push_back(this);
}

void GameObject::zd_HierarchyLeave() {
    zd_FatherSet(nullptr);
    for (GameObject* c : children) c->father = nullptr;
    children.clear();
}

void GameObject::zd_PosSet(const core::Vec3* p) {
    // 0x710F40 -> 0x62FBE0: set the world position and place the children.
    core::Mat4 m = matrix;
    m.at(0, 3) = p->x;
    m.at(1, 3) = p->y;
    m.at(2, 3) = p->z;
    zd_MatrixSetM44(&m);
}

void GameObject::zd_XAxisBankingSet(const core::Vec3* xAxis, const core::Vec3* banking) {
    // 0x710EC0: 0xB62F00 builds the rotation, 0x62FA40 sets it (the position kept)
    auto normalize = [](core::Vec3 v) {  // 0x498B70
        const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        return l > 0.0f ? v * (1.0f / l) : v;
    };

    auto cross = [](core::Vec3 a, core::Vec3 b) {  // 0x498B10
        return core::Vec3{a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
    };

    const core::Vec3 x = normalize(*xAxis);
    core::Vec3 z = normalize(*banking);
    core::Vec3 y = cross(z, x);

    if (std::fabs(y.x) <= 1e-7f && std::fabs(y.y) <= 1e-7f && std::fabs(y.z) <= 1e-7f) {  // 0x498CB0
        z.y = z.y + 1.0f;
        y = cross(z, x);
    }

    y = normalize(y);  // 0x498C00
    z = cross(x, y);
    const core::Vec3 axes[3] = {x, y, z};
    zd_RotationSet(axes);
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
    const core::Vec3 axes[3] = {x, y, z};
    zd_RotationSet(axes);
}

void GameObject::zd_BankingSightSet(const core::Vec3* banking, const core::Vec3* sight) {
    // 0x710E80: 0xB63390 builds the rotation keeping the banking (Z), 0x62FA40 sets it (the position kept)
    auto normalize = [](core::Vec3 v) {  // 0x498B70
        const f32 l = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        return l > 0.0f ? v * (1.0f / l) : v;
    };

    auto cross = [](core::Vec3 a, core::Vec3 b) {  // 0x498B10
        return core::Vec3{a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
    };

    core::Vec3 y = normalize(*sight);
    const core::Vec3 z = normalize(*banking);
    core::Vec3 x = cross(y, z);

    if (std::fabs(x.x) <= 1e-7f && std::fabs(x.y) <= 1e-7f && std::fabs(x.z) <= 1e-7f) {  // 0x498CB0
        y.x = y.x + 1.0f;
        x = cross(y, z);
    }

    x = normalize(x);  // 0x498C00
    y = cross(z, x);
    const core::Vec3 axes[3] = {x, y, z};
    zd_RotationSet(axes);
}

void GameObject::zd_RotationSet(const core::Vec3 (&axes)[3]) {
    // 0x62FA40 -> 0x4B5EF0: the rotation rows (the block's +0x40), and with a scale (+0x8C bit 1)
    // the drawn matrix (+0x00) the scale times them (0x4B5C50, 0x4B0EE0); the position kept, a
    // matrix change (0x62F3F0(0)), the children placed
    core::Mat4 m = matrix;
    for (int c = 0; c < 3; c++) {
        core::Vec3 a = axes[c];
        m.at(0, c) = a.x;
        m.at(1, c) = a.y;
        m.at(2, c) = a.z;
    }

    if (scaled) {
        const core::Mat4 rotation = m;
        mth::mul3x3(m, scale, rotation);
    }

    zd_MatrixSetM44(&m);
}

core::Vec3 GameObject::axis(int c) const {
    // The rotation's row c (the block's +0x40 + 0x10 x c), without the scale
    const core::Mat4 rotation = scaled ? mth::mul(mth::invertAffine(scale), matrix) : matrix;
    return {rotation.at(0, c), rotation.at(1, c), rotation.at(2, c)};
}

void GameObject::zd_ScaleSet(core::Vec3 s) {
    // 0x6D2AC0 (OBJ_ScaleSet): nothing for an unscaled object given (0, 0, 0) or (1, 1, 1); else
    // 0x62FB10(diag(s), 1, 1) -> 0x62FD60: within 1e-4 of the identity the scale goes (0x62FD20:
    // the drawn matrix the rotation again), else the drawn matrix is diag(s) times the rotation
    // rows (0x4B0D20); a change of matrix and scale (0x62F3F0(1): pending flags 0x12), the
    // children placed. [I] The block's out-of-date flag (+0x18 & 0x8000000, 0x62F340) and a
    // hierarchy child's kept local position (+0xC, 0x62F7F0) aren't mirrored: OBJ_ScaleSet's one
    // caller here scales an object without a father.
    const bool zero = s.x == 0.0f && s.y == 0.0f && s.z == 0.0f;
    const bool one = s.x == 1.0f && s.y == 1.0f && s.z == 1.0f;
    if (!scaled && (zero || one)) return;
    const core::Vec3 axes[3] = {axis(0), axis(1), axis(2)};
    if (std::fabs(s.x - 1.0f) < 0.0001f && std::fabs(s.y - 1.0f) < 0.0001f && std::fabs(s.z - 1.0f) < 0.0001f) {
        scaled = false;
        scale = core::Mat4::identity();
    } else {
        scaled = true;
        scale = core::Mat4::identity();
        scale.m[0] = s.x;
        scale.m[5] = s.y;
        scale.m[10] = s.z;
    }

    zd_RotationSet(axes);
    if (inWorld_) world_.changed(*this, 0x10);
}

void GameObject::zd_ControlRenderSet(bool render) {
    // 0x710F60 -> 0x63E620: control bit 0x20 set or cleared, then 0x632D10
    control = render ? (control | kControlRender) : (control & ~kControlRender);
    zd_RenderedUpdate();
}

void GameObject::zd_RenderedUpdate() {
    // 0x632D10
    bool rendered = (control & kControlRender) != 0;

    // +0x60 follows containing GRP modifiers, not transform fathers.
    for (const Modifier* g = group; g && rendered; g = g->owner()->group)
        rendered = g->rendered() && (g->owner()->control & kControlRendered);
    for (const GameObject* o = this; o && (o->flags & kFlagTableShape) && rendered;) {
        o = o->zd_tableLink ? o->zd_tableLink->owner : nullptr;  // +0x58[0]
        if (!o) break;
        const Modifier* skeleton = o->zd_tableLink ? o->zd_tableLink->skeleton : nullptr;  // the owner's +0x58[1]
        if ((skeleton && !skeleton->rendered()) || !(o->control & kControlRendered)) rendered = false;
    }

    const u32 before = control;
    control = rendered ? (control | kControlRendered) : (control & ~kControlRendered);
    if ((before & kControlRendered) == (control & kControlRendered)) return;

    // 0x630B40: 0x63DB30(1), then vt+0xA0 on each modifier with its render flag (+0xC & 8)
    stateChange(1);
    for (const auto& m : modifiers_)
        if (m->rendered()) m->zd_RenderChanged(rendered);
}

void GameObject::zd_ControlApplySet(bool apply) {
    // 0x6CD450 -> 0x632BA0 when the requested bit changes.
    const u32 before = control;
    control = apply ? (control | kControlApply) : (control & ~kControlApply);
    if (before != control) zd_AppliedUpdate();
}

void GameObject::zd_AppliedUpdate() {
    // 0x632BA0: each containing GRP must apply, as must its owner.
    bool applies = (control & kControlApply) != 0;
    for (const Modifier* g = group; g && applies; g = g->owner()->group)
        applies = g->applied() && (g->owner()->control & kControlApplied);

    // 0x632BA0: shape copies also follow their table owner's effective apply bit and,
    // when that owner is itself linked, its skeleton's apply flag.
    for (const GameObject* o = this; o && (o->flags & kFlagTableShape) && applies;) {
        o = o->zd_tableLink ? o->zd_tableLink->owner : nullptr;
        if (!o) break;
        const Modifier* skeleton = o->zd_tableLink ? o->zd_tableLink->skeleton : nullptr;
        if ((skeleton && !skeleton->applied()) || !(o->control & kControlApplied)) applies = false;
    }

    const u32 before = control;
    control = applies ? (control | kControlApplied) : (control & ~kControlApplied);
    if ((before & kControlApplied) == (control & kControlApplied)) return;
    world_.soundObjectEvent(applies ? 0x10 : 0xF, *this);  // 0x630A10 tells SLib first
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
        // containing GRP (+0x60) or a table's owner that doesn't show them (below).
        // [I] The show-all bit is taken as clear; the world's (+0x54) hide flag isn't mirrored.
        bool lights = (control & kControlRender) != 0, visuals = lights;

        // 0x63DB30: the containing GRP's owner supplies the lights/visuals gates.
        if (group && group->owner()) {
            if (!group->rendered() || !(group->owner()->flags & kFlagLights)) lights = false;
            if (!group->rendered() || !(group->owner()->flags & kFlagVisuals)) visuals = false;
        }

        // A table's shape object (+0x18 & 0x200): its owner's (+0x58[0]) lights and visuals bits,
        // and its link's skeleton modifier (+0x58[1]) rendered (+0xC & 8)
        if ((flags & kFlagTableShape) && zd_tableLink && zd_tableLink->owner) {
            if (!(zd_tableLink->owner->flags & kFlagLights)) lights = false;
            if (!(zd_tableLink->owner->flags & kFlagVisuals)) visuals = false;
            if (zd_tableLink->skeleton && !zd_tableLink->skeleton->rendered()) lights = visuals = false;
        }

        flags = lights ? (flags | kFlagLights) : (flags & ~kFlagLights);
        flags = visuals ? (flags | kFlagVisuals) : (flags & ~kFlagVisuals);
    }

    for (const auto& m : modifiers_) m->stateChange(changes);
    if ((changes & 4) && !zd_level) volumeUpdate();
}

void GameObject::viewportVisibilitySet(u32 value, u32 mask) {
    // 0x632B40
    for (const auto& m : modifiers_) m->viewportVisibilitySet(value, mask);
}

void GameObject::volumeUpdate() {
    // 0x63DB30 with flag 4, after the modifiers' vt+0x40: +0x64 from each component's vt+0x4C in
    // the list's order, the first as it is, an infinite one taking over a merged box, two or more
    // others the box around their object-space boxes (vt+0x2C, 0xB6ECF0; k3d::ObjectVolume::add).
    // Of the modifier classes' vtables (the 50 with the base's header, 0xC902C8 ... 0xCA6768) only eleven
    // give a volume of their own (vt+0x4C): the visual (0xCA4150, 0x7DDE10), the table (0xC9A660,
    // 0x69EAA0), the light (0xCA43E0) and the class 53 (0xCA53E8) both 0x7671E0, the particle system
    // (0xCA44C0: +0xD0), the effect (0xCA4908) and the trail (0xCA4F90) both +0xF0, the occluder
    // (0xCA4DE0: +0x38), FIRe (0xC94420: +0x2C's +0x60), class 82 (0xCA6688) and the lens flare (0xCA6768)
    // both 0x76D370. Every other class's is the base's (0x567E10: none): the skeleton, the animation,
    // the action kit, the DYN, the zone, the AI, MOTION, the sound kit, and the group (0xCA4228), the
    // events (0xC9D370), the texts (0xC9A748), the collision object (0xC9AE48), the render parameters
    // (0xCA3878), the camera (0xCA55A0), the SSG (0xCA6BC8), the sound field and the others.
    // Mirrored: the visual, the light, the table, the lens flare and the particle system (vfx/modifier.h: its
    // volume object as the preparation pass has left it). [I] The other volume classes'
    // (docs/formats/world.md, Placing objects; deviations.md T34): the object keeps no volume and is
    // placed by its position. A level object keeps the volume the scene placed it by.
    static const bool asBefore = std::getenv("ZD_NO_PARTICLE_VOLUMES") != nullptr;
    k3d::ObjectVolume v;
    const Modifier* first = nullptr;
    size_t givers = 0;

    for (const auto& m : modifiers_) {
        switch (m->type()) {
            case 3:   // visual (0x7DDE10)
            case 7:   // table (0x69EAA0)
            case 9:   // light (0x7671E0)
            case 10:  // particle system (0x7E9BE0: +0xD0)
            case 18:  // effect (0x818E30: +0xF0)
            case 83:  // lens flare (0x76D370)
                // ZD_NO_PARTICLE_VOLUMES=1: no volume, as before 2026-11-13
                if (asBefore && (m->type() == 10 || m->type() == 18)) {
                    volume.reset();
                    volumeShared_ = nullptr;
                    return;
                }

                if (std::optional<k3d::ObjectVolume> c = m->zd_Volume()) {
                    if (!givers++) first = m.get();
                    v.add(*c);
                }

                break;
            case 35:
            case 39:
            case 53:
            case 56:
            case 82:
                // a volume the engine doesn't build (the occluder's, the trail's...)
                volume.reset();
                volumeShared_ = nullptr;
                return;
            default:
                break;  // none (0x567E10)
        }
    }

    volumeShared_ = givers == 1 ? first : nullptr;
    if (v.kind == k3d::ObjectVolume::Kind::None)
        volume.reset();
    else
        volume = v;
}

void GameObject::zd_ModifierVolumeChanged(const Modifier& m) {
    // The component's volume object is the object's own (+0x64) when it was the only one that gave a volume
    if (volumeShared_ != &m || zd_level) return;
    if (std::optional<k3d::ObjectVolume> c = m.zd_Volume()) volume = *c;
}

void GameObject::zd_ControlSet(u32 set, u32 clear) {
    // 0x6CD790
    control = (control & ~clear) | set;
    zd_AppliedUpdate();

    // 0x632D10
    zd_RenderedUpdate();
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

GameObject* GameObject::resolve(zd_OBJRef* ref) { return ref ? reinterpret_cast<ObjectRef*>(ref)->object : nullptr; }

void GameObject::zd_MdfCopy(zd_OBJ* from, i32 type, i32 id, i32 at) {
    // 0x631CF0: a copy of the other object's modifier (0x633930: by class and ID), inserted at `at`
    const Modifier* src = from ? GameObject::from(from)->modifierById(u32(type), id) : nullptr;
    if (!src || at < 0) return;
    std::unique_ptr<Modifier> m = src->copy();
    Modifier* added = m.get();
    added->inserted_ = true;  // +0xC | 0x10
    modifierInsert(size_t(at), std::move(m));
    if (inWorld_) added->enterWorld();
}

void GameObject::zd_MdfCopiesRemove() {
    // 0x631100: each modifier with flag 0x10 taken out of the list (0xB75280) and deleted (its
    // vt+0x10(1)), then 0x632030 when one went. The world releases it (wor::Objects::
    // modifierRelease): a table's shape copies destroyed, its world callbacks and listeners told,
    // its memory kept until the next flush deletes the shapes that still name it.
    for (size_t i = 0; i < modifiers_.size();) {
        if (!modifiers_[i]->inserted_) {
            ++i;
            continue;
        }

        std::unique_ptr<Modifier> m = std::move(modifiers_[i]);
        modifiers_.erase(modifiers_.begin() + i64(i));
        world_.modifiersChanged();
        world_.modifierRelease(std::move(m));
    }
}

void GameObject::zd_Reinit() {
    // vt+0xB0 (0x710CD0): 0x6306C0 lists the object for its initialisation (0x630470: +0x18 | 0x10,
    // on the world's +0x41C8 list), then 0x632560 initialises the listed objects (0x632250, which
    // the flag 0x10 lets through): its sectors back to sector 0 (0x6323DD: +0x3C zeroed, +0x4C =
    // 1) and every change flag but 0x80 queued, so the flush places it again (0x63E1E0), then its
    // modifiers' init (vt+0x1C). A table's shape objects copied from it before that flush (an
    // outfit set up right after, 0x6A0760 -> 0x63D960) take sector 0 and keep it: the rebirth's
    // cinematic survivor, set up after the bag cinematic placed her elsewhere, shows her body in
    // the bed. [I] The rest of 0x632250 (the run-time control flags from the file's, the initial
    // transform, 0x62F470, and the father's initialisation) isn't mirrored here
    sectors = k3d::SectorList{};
    world_.changed(*this, kInitChanges);

    // vt+0x1C of each modifier, then vt+0xCC (0x6E9680): the first init of a new one, the world's
    // reinit pair for an AI or event modifier initialised before (the start screen's idle movie
    // starts its cinematic over each time, 0x101A7800)
    for (const auto& m : modifiers_) m->zd_ObjectReinit();
}

}  // namespace obj
