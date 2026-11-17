#include "Rabbids/Weapons/Weapon_Puppet.h"

#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Math/Matrix.h"

// rabbids::Weapon_Puppet, a weapon's body (the object a weapon entity's m_aiPuppetObject names): its constructor
// (the fields of its reflected values), init, update, the link to its other puppet (a weapon's puppet for its
// holder's other kind), the viewport and control switches, the muzzle flash and the loose casing particle a shot
// makes, and the idle effects (m_VFX_Idle: objects placed at an offset from the puppet's pivot). The double-
// barrelled shotgun's shells are in WeaponPuppetCartridges.cpp.
// Was: weapon_puppet.cpp, weapon_puppet_idle.cpp.
// Specified by docs/gameplay/melee.md 2.3, docs/gameplay/firearms.md 6.7, 10.4.

namespace Rabbids {

namespace {

// The component classes OBJ_MDFGet takes (AI table 1105: 3 the skinned visual, 6 SKL the skeleton, 7 the table,
// 0x15 DYN)
constexpr i64 kVisual = 3;
constexpr i64 kSkeleton = 6;
constexpr i64 kTable = 7;
constexpr i64 kDyn = 0x15;

// The loose casing effect's particle modifier (0x1005D8F0, the exe's 0x84A950 case 4: MDF_Geti's 0x32 is its
// emitter count, 0x33 an emitter's ID; MDF_Seti's 0x3D stops an emitter). docs/gameplay/firearms.md 10.4.
constexpr i64 kParticleModifier = 10;
constexpr i64 kParticleEmitterCount = 0x32;
constexpr i64 kParticleEmitterId = 0x33;
constexpr i64 kParticleEmitterStop = 0x3D;

// The weapon types the puppet's effects look at (the others have none): 2 the Remington 870, 0xF the double-barrelled
// shotgun, 0x10 the Benelli M4 (docs/gameplay/firearms.md); 0xE: [I] the type whose muzzle flash sits a little
// ahead of the muzzle bone (0x1005EFA0), not named further
constexpr i32 kWeaponTypePumpShotgun = 2;
constexpr i32 kWeaponTypeDoubleBarrelled = 0xF;
constexpr i32 kWeaponTypeBenelli = 0x10;
constexpr i32 kWeaponTypeMuzzleOffset = 0xE;

// How far along the puppet's sight the muzzle flash of kWeaponTypeMuzzleOffset moves (0x1005EFA0) [I]
constexpr f32 kMuzzleFlashForwardOffset = 0.15f;

// The angle the loose casing's sight is turned about the banking, in radians (0x1005D430, docs/gameplay/firearms.md
// 10.4): -60 degrees for the Benelli's, -30 degrees for the pump shotgun's
constexpr f32 kBenelliCasingAngle = -1.04719758f;
constexpr f32 kPumpShotgunCasingAngle = -0.52359879f;

// The viewport bits the other puppet gets the complement of (0x1005ECC0)
constexpr u32 kViewportBits = 0xF;

}  // namespace

Weapon_Puppet::Weapon_Puppet(const reflx::View& values) {
    // 0x1005C650 (the other effects' and the parts' fields aren't read); the shells' flags +0x374
    // and +0x380 set, their links −1
    Tuning tuning(values, kClassName);
    attachType_ = tuning.readInt("m_Weapon_AttachType");
    haveLastShootAnimation_ = tuning.readBool("m_HaveLastShootAnimation");
    m_VFX_MuzzleFlash = tuning.readKey("m_VFX_MuzzleFlash");
    m_Cartridge_VFX_Template = tuning.readKey("m_Cartridge_VFX_Template");
    m_Cartridge_DelayBeforeEjecting = tuning.readFloat("m_Cartridge_DelayBeforeEjecting");
    ejectRight_ = tuning.readKey("VFX_Ejection_Right_Shotgun");
    ejectLeft_ = tuning.readKey("VFX_Ejection_Left_Shotgun");

    for (size_t i = 0; i < values.arraySize("m_VFX_Idle"); i++) {
        Tuning link(values.element("m_VFX_Idle", i), "rabbids::Weapon_ObjectLink");
        idleEffects_.push_back({link.readKey("m_Object_Template"), link.readVec3("m_offset_fromPivot"), nullptr});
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
    visual_ = ai.OBJ_MDFGet(object, kVisual, 0);      // +0x354
    skeleton_ = ai.OBJ_MDFGet(object, kSkeleton, 0);  // +0x1FC

    // (The slave puppet: [I] not mirrored. The second visual's swap needs the game flags' bit 6,
    // [I] 0.) Its actor a weapon of type 0xF, and a copy: the shells made
    const auto* weapon = dynamic_cast<const Weapon_Entity*>(entity());
    if (weapon && weapon->weaponType() == kWeaponTypeDoubleBarrelled && ai.OBJ_IsDuplicated(object) != 0) cartridges(2);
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
    if (other_) other_->viewportSet(value ^ kViewportBits, mask);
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
    OBJ* flashTemplate = g_ai_EngineInterface->objectGet(m_VFX_MuzzleFlash);
    if (!flashTemplate) return;

    Gear::Vec3 pos = object->posGet();
    if (skeleton_) ai.SKL_GlobalTranslationGet(skeleton_, i64(i32(muzzleBone)), &pos);
    const Gear::Vec3 sight = object->sightGet();
    if (weaponType == kWeaponTypeMuzzleOffset) {
        pos.x += sight.x * kMuzzleFlashForwardOffset;
        pos.y += sight.y * kMuzzleFlashForwardOffset;
        pos.z += sight.z * kMuzzleFlashForwardOffset;
    }

    if (OBJ* flash = ai.OBJ_DuplicatePosSet(flashTemplate, &pos)) {
        const Gear::Vec3 banking = object->bankingGet();
        flash->sightBankingSet(&sight, &banking);

        // PAR_ResetOldMatrix (AI table 1207): a fresh PAR instance starts with this matrix.
        ai.OBJ_ControlApplySet(flash, 1);
        ai.OBJ_ControlRenderSet(flash, 1);
        ai.OBJ_HieSetFather(flash, object);
    }
}

void Weapon_Puppet::casingEject(u32 ejectBone, i32 weaponType) {
    // 0x1005D7C0 / 0x1005D430: the effect is loose, at the table's first (...fxEject) bone.
    if (!m_Cartridge_VFX_Template) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* casingTemplate = g_ai_EngineInterface->objectGet(m_Cartridge_VFX_Template);
    if (!casingTemplate) return;

    Gear::Vec3 pos = object->posGet();
    if (skeleton_) ai.SKL_GlobalTranslationGet(skeleton_, i64(i32(ejectBone)), &pos);
    OBJ* casing = ai.OBJ_DuplicatePosSet(casingTemplate, &pos);
    if (!casing) return;

    Gear::Vec3 sight = object->sightGet();
    const Gear::Vec3 banking = object->bankingGet();
    f32 angle = 0.0f;

    if (weaponType == kWeaponTypeBenelli)
        angle = kBenelliCasingAngle;
    else if (weaponType == kWeaponTypePumpShotgun)
        angle = kPumpShotgunCasingAngle;

    if (angle != 0.0f) {
        // The sight turned by `angle` about the banking (Rodrigues' rotation)
        const f32 cosine = std::cos(angle);
        const f32 sine = std::sin(angle);
        const f32 alongBanking = Gear::dot(banking, sight);
        const Gear::Vec3 cross = Gear::cross(banking, sight);

        sight = {sight.x * cosine + cross.x * sine + banking.x * alongBanking * (1.0f - cosine),
                 sight.y * cosine + cross.y * sine + banking.y * alongBanking * (1.0f - cosine),
                 sight.z * cosine + cross.z * sine + banking.z * alongBanking * (1.0f - cosine)};
    }

    casing->sightBankingSet(&sight, &banking);
    ai.OBJ_ControlRenderSet(casing, 1);
    ai.OBJ_ControlApplySet(casing, 1);
    ejectedCasing_ = ai.OBJ_ObjRefGet(casing);
}

void Weapon_Puppet::casingStop() {
    // 0x1005D8F0: the next pass stops the loose effect's particle emitters.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* casing = ejectedCasing_ ? ai.SCR_ObjRefResolve(ejectedCasing_) : nullptr;
    MDF* particle = casing ? ai.OBJ_MDFGet(casing, kParticleModifier, 0) : nullptr;

    if (!particle) return;

    const i64 emitterCount = ai.MDF_Geti(particle, kParticleEmitterCount, 0);
    for (i64 i = 0; i < emitterCount; i++)
        ai.MDF_Seti(particle, kParticleEmitterStop, ai.MDF_Geti(particle, kParticleEmitterId, i), 0);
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

    // The four shells
    for (int i = 0; i < 4; ++i) {
        if (OBJ* shell = cartridge(i)) ai.OBJ_ControlRenderSet(shell, on);
    }
}

void Weapon_Puppet::idleEffectsCreate() {
    // 0x1005D080: only links with a nonzero pivot offset; create once, place at the
    // puppet position plus the offset, parent to the puppet, then apply and render.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (IdleEffect& link : idleEffects_) {
        if (link.instance && ai.SCR_ObjRefResolve(link.instance)) continue;
        if (!link.objectTemplate || (link.offset.x == 0 && link.offset.y == 0 && link.offset.z == 0)) continue;

        OBJ* effectTemplate = g_ai_EngineInterface->objectGet(link.objectTemplate);
        if (!effectTemplate) continue;

        Gear::Vec3 pos = object->posGet();
        OBJ* effect = ai.OBJ_DuplicatePosSet(effectTemplate, &pos);
        if (!effect) continue;

        link.instance = ai.OBJ_ObjRefGet(effect);
        pos += link.offset;
        effect->posSet(&pos);
        ai.OBJ_HieSetFather(effect, object);
        ai.OBJ_ControlRenderSet(effect, 1);
        ai.OBJ_ControlApplySet(effect, 1);
    }
}

void Weapon_Puppet::idleEffectsShow(bool on) {
    // 0x1005EF30: visibility only; the effect keeps updating while hidden.
    for (const IdleEffect& link : idleEffects_) {
        OBJ* effect = link.instance ? g_AIFunctionTable->SCR_ObjRefResolve(link.instance) : nullptr;
        if (effect) g_AIFunctionTable->OBJ_ControlRenderSet(effect, on ? 1 : 0);
    }
}

}  // namespace Rabbids
