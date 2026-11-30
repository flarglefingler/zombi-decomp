#include "Objects/GameObject.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Log.h"
#include "Math/Matrices.h"
#include "Objects/Object.h"
#include "World/Objects.h"

// GameObject (source): the game object's methods, in the order of the header's blocks.
//   the modifier list     the object's modifiers: find, count, insert, apply (0x63D530), copy (OBJ_Duplicate)
//   the matrix            the world matrix and the hierarchy: set, children placed, rotations built from axes, scale
//   control and state     the apply and render bits (0x632BA0, 0x632D10), the lights and visuals bits (0x63DB30),
//                         the volume the modifiers give, the modifier copies (OBJ_MdfCopy) and the reinit
// Specified in docs/formats/world.md (Placing objects) and docs/deviations.md (T34, T80, T130).

namespace LyN::Objects {

namespace {

// What a copy takes from its model (0x633320): the model's run-time flags (+0x18) without the pause bits
constexpr u32 kFlagsCopiedByDuplicate = 0x30C000;  // the pause bits 0x300000 and the 0xC000 bits among them

// [I] The hierarchy flag (+0xC) that makes a world move keep the child's local matrix as it is, instead of working
// it out again from the father's (0x62EC80); the exe's meaning of the bit isn't traced
constexpr u32 kHierarchyKeepsLocal = 0x10000;

// The events SLib is told when an object's apply bit changes (0x630A10)
constexpr u32 kObjectEventApplied = 0x10;     // the object applies now
constexpr u32 kObjectEventNotApplied = 0xF;   // the object stopped applying

// OBJ_ScaleSet (0x62FD20): a scale within this of (1, 1, 1) is no scale
constexpr f32 kScaleIdentityTolerance = 0.0001f;

constexpr int kMatrixFloats = 16;  // the floats of a 4 x 4 matrix (the NaN trace's count)

// The modifier classes volumeUpdate tells apart (the ones Objects/Object.h doesn't name). Eleven classes give a
// volume (the comment in volumeUpdate); those named here are the ones this file mirrors or knows the engine doesn't.
constexpr u32 kVolumeClassTable = 7;      // the table (0x69EAA0)
constexpr u32 kVolumeClassEffect = 18;    // the effect (0x818E30: +0xF0)
constexpr u32 kVolumeClassOccluder = 35;  // the occluder (0xCA4DE0: +0x38)
constexpr u32 kVolumeClass53 = 53;        // class 53 (0xCA53E8: 0x7671E0)
constexpr u32 kVolumeClassFire = 56;      // FIRe (0xC94420: +0x2C's +0x60)
constexpr u32 kVolumeClass82 = 82;        // class 82 (0xCA6688: 0x76D370)

// The helpers of the three rotation builders (0xB62F00, 0xB63050, 0xB63390): unit vector, cross product.
// Lambdas and not functions: as functions the compiler lays bankingSightSet out differently (checked)
auto normalizeOrKeep = [](Gear::Vec3 vector) {  // 0x498B70
    const f32 length = std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
    return length > 0.0f ? vector * (1.0f / length) : vector;
};

auto crossProduct = [](Gear::Vec3 a, Gear::Vec3 b) {  // 0x498B10
    return Gear::Vec3{a.y * b.z - b.y * a.z, b.x * a.z - a.x * b.z, b.y * a.x - a.y * b.x};
};

}  // namespace

GameObject::~GameObject() {
    if (ref_) ref_->object = nullptr;
    for (const auto& component : modifiers_) world_.modifierForget(component.get());
}

Modifier* GameObject::modifier(u32 type, size_t index) const {
    for (const auto& component : modifiers_)
        if (component->type() == type && index-- == 0) return component.get();
    return nullptr;
}

Modifier* GameObject::modifierById(u32 type, i32 id) const {
    for (const auto& component : modifiers_)
        if (component->type() == type && component->id() == id) return component.get();
    return nullptr;
}

size_t GameObject::modifierCount(u32 type) const {
    return size_t(std::count_if(modifiers_.begin(), modifiers_.end(),
                                [&](const auto& component) { return component->type() == type; }));
}

void GameObject::modifierInsert(size_t at, std::unique_ptr<Modifier> newModifier) {
    newModifier->owner_ = this;
    world_.modifierTrack(newModifier.get());
    modifiers_.insert(modifiers_.begin() + std::min(at, modifiers_.size()), std::move(newModifier));
    world_.modifiersChanged();
}

void GameObject::apply(f32 dt) {
    for (const auto& component : modifiers_) {
        if (!component->applied()) continue;  // 0x63D530: the modifiers with apply flag 2
        component->apply(dt);
        component->callbacksRun(ai::kCallbackAfterApply);
    }
}

GameObject* GameObject::duplicate(const Gear::Mat4* transform) {
    GameObject* copy = world_.add(std::make_unique<GameObject>(world_, key_, true));

    // 0x633320 copies the model's +0x18 (the pause bits 0x300000 and the 0xC000 bits among them) and
    // sets the copy's control flag 0x4000000 before its initialisation (0x632250), which then leaves
    // those bits as copied instead of setting them from the world's pauses (add() did)
    copy->flags = (copy->flags & ~kFlagsCopiedByDuplicate) | (flags & kFlagsCopiedByDuplicate);
    copy->matrix = transform ? *transform : matrix;
    copy->scale = scale;  // 0x633320 copies the transform block, including scale.
    copy->scaled = scaled;
    copy->initMatrix = initMatrix;  // [I] the block's initial copy (+0x90) taken as copied with it
    copy->duplicated = true;        // 0x633320 with OBJ_Duplicate's flag 1: +0x18 | 0x10000000
    copy->applyRank = applyRank;
    copy->renderRank = renderRank;
    copy->customBitsInit = customBitsInit;  // (the block's +0x1C copied)
    copy->customBits = customBitsInit;      // its initialisation's (0x632250: +0x20 = +0x1C)
    copy->dynamicState = dynamicState;
    copy->sectoMask = sectoMask;
    copy->sectoExceptions = sectoExceptions;

    // The initialisation (0x632250) starts it in sector 0 (+0x3C zeroed, +0x4C = 1: 0x6323DD,
    // 0x632400) until the flush places it; a table's shape objects made before then (its outfit,
    // tbl::Modifier::objectCopy) take that
    copy->sectors = LyN::K3D::SectorList{};
    copy->control = control;

    // The copy's initialisation (0x632560 -> 0x632250) ends its control flags' set-up with
    // 0x632D10: its rendered bit (0x40) from its own render bit (0x20), whatever the model's said
    copy->renderedUpdate();
    for (const auto& component : modifiers_) copy->modifierAdd(component->copy());
    for (const auto& component : copy->modifiers_) component->enterWorld();

    // OBJ_Duplicate (0x6CE3F0): the copy (0x633320, which leaves +0x18's 0x100 and 0x200 clear:
    // no table link), then the initialisation of the objects made since (0x632560 -> 0x632250),
    // which queues every change flag but 0x80 for the flush (+0x6C) before its modifiers' init
    // (vt+0x1C): the object is flushed before the objects its init makes (a table's shape
    // objects, whose lights and visuals read their owner's, 0x63DB30)
    world_.changed(*copy, kInitChanges);
    for (const auto& component : copy->modifiers_) component->init();

    return copy;
}

OBJ* GameObject::duplicate(bool) { return duplicate(); }

void GameObject::matrixSetM44(const Gear::Mat4* newMatrix) {
    // 0x710F00 -> 0x62F880(1, 1) -> 0x62EC80: retain an explicit world move in father space.
    hierarchyMatrixSet(*newMatrix);
    if (father && (hierarchyFlags & kHierarchyKeepsLocal) == 0)
        hierarchyLocal = LyN::Math::mul(matrix, LyN::Math::invertAffine(father->matrix));
}

void GameObject::hierarchyMatrixSet(const Gear::Mat4& worldMatrix) {
    Gear::nanTraceCheck("GameObject matrix", worldMatrix.m, kMatrixFloats);
    matrix = worldMatrix;

    // 0x62F880 -> 0x62F3F0(0): pending flag 2, the object queued for the flush (0x60CEB0).
    if (inWorld_) world_.changed(*this, kChangeMatrix);

    // 0x6316D0 -> 0x60CE30: the object joins the list of the moved ones that the sweep-and-prune boxes are taken
    // from (0x60FF40)
    for (const auto& component : modifiers_) component->matrixSet();

    // 0x62F880's last argument (vt+0x40 0x710F00, zd_OBJ_SetPosition and 0x62FA40 pass 1) ->
    // 0x62F250(1): each child's block out of date (+0x18 | 0x8000000) and its matrix change
    // queued (0x62F3F0(0)), down the hierarchy. The flush's reads bring it up to date from its
    // father's as he is then (a PAR modifier's 0x7E9C00 -> 0x849990 -> 0x62F340 -> 0x62EB80), so
    // an effect on the camera (rank 50) takes this frame's view whatever its own rank.
    // [I] Placed here at once, local × father, rather than when read: the same matrix while the
    // father moves only through these sets (the pass still places a child before its apply)
    for (GameObject* child : children) {
        if (child->destroyed) continue;
        const Gear::Mat4 childMatrix = LyN::Math::mul(child->hierarchyLocal, matrix);
        child->hierarchyMatrixSet(childMatrix);
    }
}

void GameObject::fatherSet(GameObject* newFather) {
    // 0x62F1D0
    if (father)
        father->children.erase(std::remove(father->children.begin(), father->children.end(), this),
                               father->children.end());
    father = newFather;
    if (newFather) newFather->children.push_back(this);
}

void GameObject::hierarchyLeave() {
    fatherSet(nullptr);
    for (GameObject* child : children) child->father = nullptr;
    children.clear();
}

void GameObject::posSet(const Gear::Vec3* position) {
    // 0x710F40 -> 0x62FBE0: set the world position and place the children.
    Gear::Mat4 moved = matrix;
    moved.at(0, 3) = position->x;
    moved.at(1, 3) = position->y;
    moved.at(2, 3) = position->z;
    matrixSetM44(&moved);
}

void GameObject::xAxisBankingSet(const Gear::Vec3* xAxis, const Gear::Vec3* banking) {
    // 0x710EC0: 0xB62F00 builds the rotation, 0x62FA40 sets it (the position kept)
    const Gear::Vec3 x = normalizeOrKeep(*xAxis);
    Gear::Vec3 z = normalizeOrKeep(*banking);
    Gear::Vec3 y = crossProduct(z, x);

    if (std::fabs(y.x) <= 1e-7f && std::fabs(y.y) <= 1e-7f && std::fabs(y.z) <= 1e-7f) {  // 0x498CB0
        z.y = z.y + 1.0f;
        y = crossProduct(z, x);
    }

    y = normalizeOrKeep(y);  // 0x498C00
    z = crossProduct(x, y);
    const Gear::Vec3 axes[3] = {x, y, z};
    rotationSet(axes);
}

void GameObject::sightBankingSet(const Gear::Vec3* sight, const Gear::Vec3* banking) {
    // 0x710F90: 0xB63050 builds the rotation, 0x62FA40 sets it (the position kept)
    const Gear::Vec3 y = normalizeOrKeep(*sight);
    Gear::Vec3 z = normalizeOrKeep(*banking);
    Gear::Vec3 x = crossProduct(y, z);

    if (std::fabs(x.x) <= 1e-7f && std::fabs(x.y) <= 1e-7f && std::fabs(x.z) <= 1e-7f) {  // 0x498CB0
        z.y = z.y + 1.0f;
        x = crossProduct(y, z);
    }

    x = normalizeOrKeep(x);  // 0x498C00
    z = crossProduct(x, y);
    const Gear::Vec3 axes[3] = {x, y, z};
    rotationSet(axes);
}

void GameObject::bankingSightSet(const Gear::Vec3* banking, const Gear::Vec3* sight) {
    // 0x710E80: 0xB63390 builds the rotation keeping the banking (Z), 0x62FA40 sets it (the position kept)
    Gear::Vec3 y = normalizeOrKeep(*sight);
    const Gear::Vec3 z = normalizeOrKeep(*banking);
    Gear::Vec3 x = crossProduct(y, z);

    if (std::fabs(x.x) <= 1e-7f && std::fabs(x.y) <= 1e-7f && std::fabs(x.z) <= 1e-7f) {  // 0x498CB0
        y.x = y.x + 1.0f;
        x = crossProduct(y, z);
    }

    x = normalizeOrKeep(x);  // 0x498C00
    y = crossProduct(z, x);
    const Gear::Vec3 axes[3] = {x, y, z};
    rotationSet(axes);
}

void GameObject::rotationSet(const Gear::Vec3 (&axes)[3]) {
    // 0x62FA40 -> 0x4B5EF0: the rotation rows (the block's +0x40), and with a scale (+0x8C bit 1)
    // the drawn matrix (+0x00) the scale times them (0x4B5C50, 0x4B0EE0); the position kept, a
    // matrix change (0x62F3F0(0)), the children placed
    Gear::Mat4 rotated = matrix;
    for (int row = 0; row < 3; row++) {
        Gear::Vec3 rowAxis = axes[row];
        rotated.at(0, row) = rowAxis.x;
        rotated.at(1, row) = rowAxis.y;
        rotated.at(2, row) = rowAxis.z;
    }

    if (scaled) {
        const Gear::Mat4 rotation = rotated;
        LyN::Math::mul3x3(rotated, scale, rotation);
    }

    matrixSetM44(&rotated);
}

Gear::Vec3 GameObject::axis(int row) const {
    // The rotation's row `row` (the block's +0x40 + 0x10 x row), without the scale
    const Gear::Mat4 rotation = scaled ? LyN::Math::mul(LyN::Math::invertAffine(scale), matrix) : matrix;
    return {rotation.at(0, row), rotation.at(1, row), rotation.at(2, row)};
}

void GameObject::scaleSet(Gear::Vec3 factors) {
    // 0x6D2AC0 (OBJ_ScaleSet): nothing for an unscaled object given (0, 0, 0) or (1, 1, 1); else
    // 0x62FB10(diag(s), 1, 1) -> 0x62FD60: within 1e-4 of the identity the scale goes (0x62FD20:
    // the drawn matrix the rotation again), else the drawn matrix is diag(s) times the rotation
    // rows (0x4B0D20); a change of matrix and scale (0x62F3F0(1): pending flags 0x12), the
    // children placed. [I] The block's out-of-date flag (+0x18 & 0x8000000, 0x62F340) and a
    // hierarchy child's kept local position (+0xC, 0x62F7F0) aren't mirrored: OBJ_ScaleSet's one
    // caller here scales an object without a father.
    const bool zero = factors.x == 0.0f && factors.y == 0.0f && factors.z == 0.0f;
    const bool one = factors.x == 1.0f && factors.y == 1.0f && factors.z == 1.0f;
    if (!scaled && (zero || one)) return;

    const Gear::Vec3 axes[3] = {axis(0), axis(1), axis(2)};
    if (std::fabs(factors.x - 1.0f) < kScaleIdentityTolerance &&
        std::fabs(factors.y - 1.0f) < kScaleIdentityTolerance &&
        std::fabs(factors.z - 1.0f) < kScaleIdentityTolerance) {
        scaled = false;
        scale = Gear::Mat4::identity();
    } else {
        scaled = true;
        scale = Gear::Mat4::identity();
        scale.m[0] = factors.x;   // the diagonal of the scale matrix: elements 0, 5 and 10
        scale.m[5] = factors.y;
        scale.m[10] = factors.z;
    }

    rotationSet(axes);
    if (inWorld_) world_.changed(*this, kChangeScale);
}

void GameObject::controlRenderSet(bool render) {
    // 0x710F60 -> 0x63E620: control bit 0x20 set or cleared, then 0x632D10
    control = render ? (control | kControlRender) : (control & ~kControlRender);
    renderedUpdate();
}

void GameObject::renderedUpdate() {
    // 0x632D10
    bool rendered = (control & kControlRender) != 0;

    // +0x60 follows containing GRP modifiers, not transform fathers.
    for (const Modifier* container = group; container && rendered; container = container->owner()->group)
        rendered = container->rendered() && (container->owner()->control & kControlRendered);
    for (const GameObject* current = this; current && (current->flags & kFlagTableShape) && rendered;) {
        current = current->tableLink ? current->tableLink->owner : nullptr;  // +0x58[0]
        if (!current) break;
        const Modifier* skeleton = current->tableLink ? current->tableLink->skeleton : nullptr;  // the owner's +0x58[1]
        if ((skeleton && !skeleton->rendered()) || !(current->control & kControlRendered)) rendered = false;
    }

    const u32 before = control;
    control = rendered ? (control | kControlRendered) : (control & ~kControlRendered);
    if ((before & kControlRendered) == (control & kControlRendered)) return;

    // 0x630B40: 0x63DB30(1), then vt+0xA0 on each modifier with its render flag (+0xC & 8)
    stateChange(kChangeRenderState);
    for (const auto& component : modifiers_)
        if (component->rendered()) component->renderChanged(rendered);
}

void GameObject::controlApplySet(bool apply) {
    // 0x6CD450 -> 0x632BA0 when the requested bit changes.
    const u32 before = control;
    control = apply ? (control | kControlApply) : (control & ~kControlApply);
    if (before != control) appliedUpdate();
}

void GameObject::appliedUpdate() {
    // 0x632BA0: each containing GRP must apply, as must its owner.
    bool applies = (control & kControlApply) != 0;
    for (const Modifier* container = group; container && applies; container = container->owner()->group)
        applies = container->applied() && (container->owner()->control & kControlApplied);

    // 0x632BA0: shape copies also follow their table owner's effective apply bit and,
    // when that owner is itself linked, its skeleton's apply flag.
    for (const GameObject* current = this; current && (current->flags & kFlagTableShape) && applies;) {
        current = current->tableLink ? current->tableLink->owner : nullptr;
        if (!current) break;
        const Modifier* skeleton = current->tableLink ? current->tableLink->skeleton : nullptr;
        if ((skeleton && !skeleton->applied()) || !(current->control & kControlApplied)) applies = false;
    }

    const u32 before = control;
    control = applies ? (control | kControlApplied) : (control & ~kControlApplied);
    if ((before & kControlApplied) == (control & kControlApplied)) return;

    // 0x630A10 tells SLib first
    world_.soundObjectEvent(applies ? kObjectEventApplied : kObjectEventNotApplied, *this);
    for (const auto& component : modifiers_)
        if (component->applied()) component->applyChanged(applies, false);
}

void GameObject::stateChange(u32 changes) {
    // 0x63DB30, for an object in the world (+0x18 & 0x400000) or with change flag 0x200
    if (!inWorld_ && !(changes & kChangeNotInWorld)) return;
    if (changes & kChangeRenderState) {
        // Its lights and visuals show when it's asked to render (control 0x20, or the global
        // show-all bit, DAT_00D32724 +8 & 4) and nothing hides it: the hide-all bits (+0x18 &
        // 0xC000, 0x6B3310), control flag 0x1000 (which moves the visuals bit to 0x800000), a
        // containing GRP (+0x60) or a table's owner that doesn't show them (below).
        // [I] The show-all bit is taken as clear; the world's (+0x54) hide flag isn't mirrored.
        bool lights = (control & kControlRender) != 0;
        bool visuals = lights;

        // 0x63DB30: the containing GRP's owner supplies the lights/visuals gates.
        if (group && group->owner()) {
            if (!group->rendered() || !(group->owner()->flags & kFlagLights)) lights = false;
            if (!group->rendered() || !(group->owner()->flags & kFlagVisuals)) visuals = false;
        }

        // A table's shape object (+0x18 & 0x200): its owner's (+0x58[0]) lights and visuals bits,
        // and its link's skeleton modifier (+0x58[1]) rendered (+0xC & 8)
        if ((flags & kFlagTableShape) && tableLink && tableLink->owner) {
            if (!(tableLink->owner->flags & kFlagLights)) lights = false;
            if (!(tableLink->owner->flags & kFlagVisuals)) visuals = false;
            if (tableLink->skeleton && !tableLink->skeleton->rendered()) {
                lights = false;
                visuals = false;
            }
        }

        flags = lights ? (flags | kFlagLights) : (flags & ~kFlagLights);
        flags = visuals ? (flags | kFlagVisuals) : (flags & ~kFlagVisuals);
    }

    for (const auto& component : modifiers_) component->stateChange(changes);
    if ((changes & kChangeVolume) && !level) volumeUpdate();
}

void GameObject::viewportVisibilitySet(u32 value, u32 mask) {
    // 0x632B40
    for (const auto& component : modifiers_) component->viewportVisibilitySet(value, mask);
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
    // Mirrored: the visual, the light, the table, the lens flare and the particle system (Particles/ParticleModifier.h: its
    // volume object as the preparation pass has left it). [I] The other volume classes'
    // (docs/formats/world.md, Placing objects; deviations.md T34): the object keeps no volume and is
    // placed by its position. A level object keeps the volume the scene placed it by.
    static const bool asBefore = Gear::switchGet("ZD_NO_PARTICLE_VOLUMES") != nullptr;
    LyN::K3D::ObjectVolume combined;
    const Modifier* firstGiver = nullptr;
    size_t giverCount = 0;

    for (const auto& component : modifiers_) {
        switch (component->type()) {
            case kComponentVisual:  // visual (0x7DDE10)
            case kVolumeClassTable:  // table (0x69EAA0)
            case kComponentLight:  // light (0x7671E0)
            case kComponentParticles:  // particle system (0x7E9BE0: +0xD0)
            case kVolumeClassEffect:  // effect (0x818E30: +0xF0)
            case kComponentLensFlare:  // lens flare (0x76D370)
                // ZD_NO_PARTICLE_VOLUMES=1: no volume, as before 2026-11-13
                if (asBefore && (component->type() == kComponentParticles || component->type() == kVolumeClassEffect)) {
                    volume.reset();
                    volumeShared_ = nullptr;
                    return;
                }

                if (std::optional<LyN::K3D::ObjectVolume> componentVolume = component->volume()) {
                    if (!giverCount++) firstGiver = component.get();
                    combined.add(*componentVolume);
                }

                break;
            case kVolumeClassOccluder:
            case kComponentTrail:
            case kVolumeClass53:
            case kVolumeClassFire:
            case kVolumeClass82:
                // a volume the engine doesn't build (the occluder's, the trail's...)
                volume.reset();
                volumeShared_ = nullptr;
                return;
            default:
                break;  // none (0x567E10)
        }
    }

    volumeShared_ = giverCount == 1 ? firstGiver : nullptr;
    if (combined.kind == LyN::K3D::ObjectVolume::Kind::None)
        volume.reset();
    else
        volume = combined;
}

void GameObject::modifierVolumeChanged(const Modifier& changed) {
    // The component's volume object is the object's own (+0x64) when it was the only one that gave a volume
    if (volumeShared_ != &changed || level) return;
    if (std::optional<LyN::K3D::ObjectVolume> changedVolume = changed.volume()) volume = *changedVolume;
}

void GameObject::controlSet(u32 set, u32 clear) {
    // 0x6CD790
    control = (control & ~clear) | set;
    appliedUpdate();

    // 0x632D10
    renderedUpdate();
}

void GameObject::mdfMerge(OBJ* source, i32 type, i32 id) {
    const Modifier* sourceModifier = source ? GameObject::from(source)->modifierById(u32(type), id) : nullptr;
    if (!sourceModifier) return;
    std::unique_ptr<Modifier> copied = sourceModifier->copy();
    Modifier* added = copied.get();
    modifierAdd(std::move(copied));
    if (inWorld_) added->enterWorld();
}

OBJRef* GameObject::ref() {
    if (!ref_) ref_ = world_.refMake(*this);
    return reinterpret_cast<OBJRef*>(ref_);
}

GameObject* GameObject::resolve(OBJRef* ref) { return ref ? reinterpret_cast<ObjectRef*>(ref)->object : nullptr; }

void GameObject::mdfCopy(OBJ* source, i32 type, i32 id, i32 at) {
    // 0x631CF0: a copy of the other object's modifier (0x633930: by class and ID), inserted at `at`
    const Modifier* sourceModifier = source ? GameObject::from(source)->modifierById(u32(type), id) : nullptr;
    if (!sourceModifier || at < 0) return;
    std::unique_ptr<Modifier> copied = sourceModifier->copy();
    Modifier* added = copied.get();
    added->inserted_ = true;  // +0xC | 0x10
    modifierInsert(size_t(at), std::move(copied));
    if (inWorld_) added->enterWorld();
}

void GameObject::mdfCopiesRemove() {
    // 0x631100: each modifier with flag 0x10 taken out of the list (0xB75280) and deleted (its
    // vt+0x10(1)), then 0x632030 when one went. The world releases it (wor::Objects::
    // modifierRelease): a table's shape copies destroyed, its world callbacks and listeners told,
    // its memory kept until the next flush deletes the shapes that still name it.
    for (size_t i = 0; i < modifiers_.size();) {
        if (!modifiers_[i]->inserted_) {
            ++i;
            continue;
        }

        std::unique_ptr<Modifier> removed = std::move(modifiers_[i]);
        modifiers_.erase(modifiers_.begin() + i64(i));
        world_.modifiersChanged();
        world_.modifierRelease(std::move(removed));
    }
}

void GameObject::reinit() {
    // vt+0xB0 (0x710CD0): 0x6306C0 lists the object for its initialisation (0x630470: +0x18 | 0x10,
    // on the world's +0x41C8 list), then 0x632560 initialises the listed objects (0x632250, which
    // the flag 0x10 lets through): its sectors back to sector 0 (0x6323DD: +0x3C zeroed, +0x4C =
    // 1) and every change flag but 0x80 queued, so the flush places it again (0x63E1E0), then its
    // modifiers' init (vt+0x1C). A table's shape objects copied from it before that flush (an
    // outfit set up right after, 0x6A0760 -> 0x63D960) take sector 0 and keep it: the rebirth's
    // cinematic survivor, set up after the bag cinematic placed her elsewhere, shows her body in
    // the bed. [I] The rest of 0x632250 (the run-time control flags from the file's, the initial
    // transform, 0x62F470, and the father's initialisation) isn't mirrored here
    sectors = LyN::K3D::SectorList{};
    world_.changed(*this, kInitChanges);

    // vt+0x1C of each modifier, then vt+0xCC (0x6E9680): the first init of a new one, the world's
    // reinit pair for an AI or event modifier initialised before (the start screen's idle movie
    // starts its cinematic over each time, 0x101A7800)
    for (const auto& component : modifiers_) component->objectReinit();
}

}  // namespace LyN::Objects
