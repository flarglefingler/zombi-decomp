#include "Rabbids/Weapons/Weapon_Puppet.h"

#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Math/Matrix.h"

// Weapon_Puppet (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   weapon_puppet.cpp                             (no class of its own)
//   weapon_puppet_idle.cpp                        (no class of its own)

namespace Rabbids {

namespace {
constexpr i64 kVisual = 3, kSkeleton = 6, kTable = 7, kDyn = 0x15;
}

Weapon_Puppet::Weapon_Puppet(const reflx::View& values) {
    // 0x1005C650 (the other effects' and the parts' fields aren't read); the shells' flags +0x374
    // and +0x380 set, their links −1
    Tuning t(values, kClassName);
    attachType_ = t.i("m_Weapon_AttachType");
    haveLastShootAnimation_ = t.b("m_HaveLastShootAnimation");
    m_VFX_MuzzleFlash = t.key("m_VFX_MuzzleFlash");
    m_Cartridge_VFX_Template = t.key("m_Cartridge_VFX_Template");
    m_Cartridge_DelayBeforeEjecting = t.f("m_Cartridge_DelayBeforeEjecting");
    ejectRight_ = t.key("VFX_Ejection_Right_Shotgun");
    ejectLeft_ = t.key("VFX_Ejection_Left_Shotgun");
    for (size_t i = 0; i < values.arraySize("m_VFX_Idle"); i++) {
        Tuning link(values.element("m_VFX_Idle", i), "rabbids::Weapon_ObjectLink");
        idleEffects_.push_back({link.key("m_Object_Template"), link.v("m_offset_fromPivot"), nullptr});
    }
}

void Weapon_Puppet::init() {
    // 0x1005F1C0 -> 0x10275DC0, the Puppet's init: the recorded sounds' state (+0x1E0..+0x1EC −1),
    // the action kit, the table (+0x200), the generic-action map (vt+0x144: none), the tree
    // (vt+0x114), the node current, the action stopped (vt+0x12C); (vt+0x188 with a weapon: none);
    // the sound helper (0x10039B30) and its untracked lists; the DYN (+0x1F8: none)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    recordedItem_ = recordedInstance_ = -1;
    table_ = ai.OBJ_MDFGet(object, kTable, 0);

    // (0x1005F1C0's own: action 0 on the node, ACT_NodeActionSet with the flags +0x104, 0 here)
    actions_.init(object, nullptr, 0);
    sounds_.init(object);
    dyn_ = ai.OBJ_MDFGet(object, kDyn, 0);
    visual_ = ai.OBJ_MDFGet(object, kVisual, 0);    // +0x354
    skeleton_ = ai.OBJ_MDFGet(object, kSkeleton, 0);  // +0x1FC

    // (The slave puppet: [I] not mirrored. The second visual's swap needs the game flags' bit 6,
    // [I] 0.) Its actor a weapon of type 0xF, and a copy: the shells made
    const auto* w = dynamic_cast<const Weapon_Entity*>(entity());
    if (w && w->weaponType() == 0xF && ai.OBJ_IsDuplicated(object) != 0) cartridges(2);
}

void Weapon_Puppet::otherSet(Weapon_Puppet* other) {
    // 0x1005EB80
    if (!other) {
        otherObject_ = nullptr;
        other_ = nullptr;
        return;
    }

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    otherObject_ = other->object;
    ai.OBJ_ApplyRankSet(otherObject_, ai.OBJ_ApplyRankGet(object) + 1);
    other_ = other;  // 0x1004EB30: the object's rabbids::Weapon_Puppet
}

void Weapon_Puppet::viewportSet(u32 value, u32 mask) {
    // 0x1005ECC0
    Puppet::viewportSet(value, mask);
    if (other_) other_->viewportSet(value ^ 0xF, mask);
}

void Weapon_Puppet::update(f32 dt) {
    // 0x10271390 (+0x2A8, the kit merge's request: never set on a weapon's puppet)
    groundTimerUpdate(dt);         // vt+0x160
    actions_.request(dt, object);  // vt+0x78 -> vt+0x134 (0x10273880)
}

void Weapon_Puppet::muzzleFlash(u32 muzzleBone, i32 weaponType) {
    // 0x1005EFA0: a copy at the type table's second bone, facing along the puppet's gun.
    if (!m_VFX_MuzzleFlash) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* tpl = g_ai_EngineInterface->objectGet(m_VFX_MuzzleFlash);
    if (!tpl) return;
    Gear::Vec3 pos = object->posGet();
    if (skeleton_) ai.SKL_GlobalTranslationGet(skeleton_, i64(i32(muzzleBone)), &pos);
    const Gear::Vec3 sight = object->sightGet();
    if (weaponType == 0xE) {
        pos.x += sight.x * 0.15f;
        pos.y += sight.y * 0.15f;
        pos.z += sight.z * 0.15f;
    }

    if (OBJ* fx = ai.OBJ_DuplicatePosSet(tpl, &pos)) {
        const Gear::Vec3 banking = object->bankingGet();
        fx->sightBankingSet(&sight, &banking);

        // PAR_ResetOldMatrix (AI table 1207): a fresh PAR instance starts with this matrix.
        ai.OBJ_ControlApplySet(fx, 1);
        ai.OBJ_ControlRenderSet(fx, 1);
        ai.OBJ_HieSetFather(fx, object);
    }
}

void Weapon_Puppet::casingEject(u32 ejectBone, i32 weaponType) {
    // 0x1005D7C0 / 0x1005D430: the effect is loose, at the table's first (...fxEject) bone.
    if (!m_Cartridge_VFX_Template) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* tpl = g_ai_EngineInterface->objectGet(m_Cartridge_VFX_Template);
    if (!tpl) return;
    Gear::Vec3 pos = object->posGet();
    if (skeleton_) ai.SKL_GlobalTranslationGet(skeleton_, i64(i32(ejectBone)), &pos);
    OBJ* fx = ai.OBJ_DuplicatePosSet(tpl, &pos);
    if (!fx) return;
    Gear::Vec3 sight = object->sightGet();
    const Gear::Vec3 banking = object->bankingGet();
    const f32 angle = weaponType == 0x10 ? -1.04719758f : weaponType == 2 ? -0.52359879f : 0.0f;

    if (angle != 0.0f) {
        const f32 c = std::cos(angle), s = std::sin(angle), d = Gear::dot(banking, sight);
        const Gear::Vec3 cross = Gear::cross(banking, sight);
        sight = {sight.x * c + cross.x * s + banking.x * d * (1.0f - c),
                 sight.y * c + cross.y * s + banking.y * d * (1.0f - c),
                 sight.z * c + cross.z * s + banking.z * d * (1.0f - c)};
    }

    fx->sightBankingSet(&sight, &banking);
    ai.OBJ_ControlRenderSet(fx, 1);
    ai.OBJ_ControlApplySet(fx, 1);
    ejectedCasing_ = ai.OBJ_ObjRefGet(fx);
}

void Weapon_Puppet::casingStop() {
    // 0x1005D8F0: the next pass stops the loose effect's particle emitters.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* fx = ejectedCasing_ ? ai.SCR_ObjRefResolve(ejectedCasing_) : nullptr;
    MDF* par = fx ? ai.OBJ_MDFGet(fx, 10, 0) : nullptr;

    if (!par) return;
    const i64 n = ai.MDF_Geti(par, 0x32, 0);
    for (i64 i = 0; i < n; i++) ai.MDF_Seti(par, 0x3D, ai.MDF_Geti(par, 0x33, i), 0);
}

void Weapon_Puppet::controlSet(bool apply, bool render) {
    // 0x1005CDA0: the linked effects stay active if either control is on.
    Puppet::controlSet(apply, render);
    if (other_) other_->controlSet(apply, render);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const int on = apply || render;
    for (const IdleEffect& link : idleEffects_) {
        OBJ* effect = link.instance ? ai.SCR_ObjRefResolve(link.instance) : nullptr;
        if (!effect) continue;
        ai.OBJ_ControlRenderSet(effect, on);
        ai.OBJ_ControlApplySet(effect, on);
    }

    for (int i = 0; i < 4; ++i)
        if (OBJ* shell = cartridge(i)) ai.OBJ_ControlRenderSet(shell, on);
}

void Weapon_Puppet::idleEffectsCreate() {
    // 0x1005D080: only links with a nonzero pivot offset; create once, place at the
    // puppet position plus the offset, parent to the puppet, then apply and render.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (IdleEffect& link : idleEffects_) {
        if (link.instance && ai.SCR_ObjRefResolve(link.instance)) continue;
        if (!link.objectTemplate || (link.offset.x == 0 && link.offset.y == 0 && link.offset.z == 0)) continue;
        OBJ* model = g_ai_EngineInterface->objectGet(link.objectTemplate);
        if (!model) continue;
        Gear::Vec3 pos = object->posGet();
        OBJ* o = ai.OBJ_DuplicatePosSet(model, &pos);
        if (!o) continue;
        link.instance = ai.OBJ_ObjRefGet(o);
        pos += link.offset;
        o->posSet(&pos);
        ai.OBJ_HieSetFather(o, object);
        ai.OBJ_ControlRenderSet(o, 1);
        ai.OBJ_ControlApplySet(o, 1);
    }
}

void Weapon_Puppet::idleEffectsShow(bool on) {
    // 0x1005EF30: visibility only; the effect keeps updating while hidden.
    for (const IdleEffect& link : idleEffects_)
        if (OBJ* o = link.instance ? g_AIFunctionTable->SCR_ObjRefResolve(link.instance) : nullptr)
            g_AIFunctionTable->OBJ_ControlRenderSet(o, on ? 1 : 0);
}

}  // namespace Rabbids
