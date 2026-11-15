#include "rabbids/weapons/weapon_puppet.h"

#include <cmath>

#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {
constexpr i64 kVisual = 3, kSkeleton = 6, kTable = 7, kDyn = 0x15;
}

Weapon_Puppet::Weapon_Puppet(const reflx::View& values) {
    // 0x1005C650 (the other effects' and the parts' fields aren't read); the shells' flags +0x374
    // and +0x380 set, their links −1
    Tuning t(values, kClassName);
    attachType_ = t.i("m_Weapon_AttachType");
    haveLastShootAnimation_ = t.b("m_HaveLastShootAnimation");
    muzzleFlashTemplate_ = t.key("m_VFX_MuzzleFlash");
    cartridgeVfxTemplate_ = t.key("m_Cartridge_VFX_Template");
    cartridgeDelay_ = t.f("m_Cartridge_DelayBeforeEjecting");
    ejectRight_ = t.key("VFX_Ejection_Right_Shotgun");
    ejectLeft_ = t.key("VFX_Ejection_Left_Shotgun");
    for (size_t i = 0; i < values.arraySize("m_VFX_Idle"); i++) {
        Tuning link(values.element("m_VFX_Idle", i), "rabbids::Weapon_ObjectLink");
        idleEffects_.push_back({link.key("m_Object_Template"), link.v("m_offset_fromPivot"), nullptr});
    }
}

void Weapon_Puppet::zd_Init() {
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

void Weapon_Puppet::zd_Update(f32 dt) {
    // 0x10271390 (+0x2A8, the kit merge's request: never set on a weapon's puppet)
    groundTimerUpdate(dt);         // vt+0x160
    actions_.request(dt, object);  // vt+0x78 -> vt+0x134 (0x10273880)
}

void Weapon_Puppet::muzzleFlash(u32 muzzleBone, i32 weaponType) {
    // 0x1005EFA0: a copy at the type table's second bone, facing along the puppet's gun.
    if (!muzzleFlashTemplate_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* tpl = g_ai_EngineInterface->zd_ObjectGet(muzzleFlashTemplate_);
    if (!tpl) return;
    core::Vec3 pos = object->zd_PosGet();
    if (skeleton_) ai.SKL_GlobalTranslationGet(skeleton_, i64(i32(muzzleBone)), &pos);
    const core::Vec3 sight = object->zd_SightGet();
    if (weaponType == 0xE) {
        pos.x += sight.x * 0.15f;
        pos.y += sight.y * 0.15f;
        pos.z += sight.z * 0.15f;
    }

    if (zd_OBJ* fx = ai.OBJ_DuplicatePosSet(tpl, &pos)) {
        const core::Vec3 banking = object->zd_BankingGet();
        fx->zd_SightBankingSet(&sight, &banking);

        // PAR_ResetOldMatrix (AI table 1207): a fresh PAR instance starts with this matrix.
        ai.OBJ_ControlApplySet(fx, 1);
        ai.OBJ_ControlRenderSet(fx, 1);
        ai.OBJ_HieSetFather(fx, object);
    }
}

void Weapon_Puppet::casingEject(u32 ejectBone, i32 weaponType) {
    // 0x1005D7C0 / 0x1005D430: the effect is loose, at the table's first (...fxEject) bone.
    if (!cartridgeVfxTemplate_) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* tpl = g_ai_EngineInterface->zd_ObjectGet(cartridgeVfxTemplate_);
    if (!tpl) return;
    core::Vec3 pos = object->zd_PosGet();
    if (skeleton_) ai.SKL_GlobalTranslationGet(skeleton_, i64(i32(ejectBone)), &pos);
    zd_OBJ* fx = ai.OBJ_DuplicatePosSet(tpl, &pos);
    if (!fx) return;
    core::Vec3 sight = object->zd_SightGet();
    const core::Vec3 banking = object->zd_BankingGet();
    const f32 angle = weaponType == 0x10 ? -1.04719758f : weaponType == 2 ? -0.52359879f : 0.0f;

    if (angle != 0.0f) {
        const f32 c = std::cos(angle), s = std::sin(angle), d = core::dot(banking, sight);
        const core::Vec3 cross = core::cross(banking, sight);
        sight = {sight.x * c + cross.x * s + banking.x * d * (1.0f - c),
                 sight.y * c + cross.y * s + banking.y * d * (1.0f - c),
                 sight.z * c + cross.z * s + banking.z * d * (1.0f - c)};
    }

    fx->zd_SightBankingSet(&sight, &banking);
    ai.OBJ_ControlRenderSet(fx, 1);
    ai.OBJ_ControlApplySet(fx, 1);
    ejectedCasing_ = ai.OBJ_ObjRefGet(fx);
}

void Weapon_Puppet::casingStop() {
    // 0x1005D8F0: the next pass stops the loose effect's particle emitters.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    zd_OBJ* fx = ejectedCasing_ ? ai.SCR_ObjRefResolve(ejectedCasing_) : nullptr;
    zd_MDF* par = fx ? ai.OBJ_MDFGet(fx, 10, 0) : nullptr;

    if (!par) return;
    const i64 n = ai.MDF_Geti(par, 0x32, 0);
    for (i64 i = 0; i < n; i++) ai.MDF_Seti(par, 0x3D, ai.MDF_Geti(par, 0x33, i), 0);
}

}  // namespace rabbids
