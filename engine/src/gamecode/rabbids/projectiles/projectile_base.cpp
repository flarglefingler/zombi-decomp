#include "rabbids/projectiles/projectile_base.h"

#include <utility>

#include "rabbids/curves.h"
#include "rabbids/entity/entity.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"
#include "rabbids/weapons/weapon_entity.h"

namespace rabbids {

namespace {

// The machine's states and events (0x10044AD0)
enum : i32 { kRoot = 5, kLaunch = 6, kFlight = 7, kImpact = 8 };

std::vector<Projectile_Base::zd_Event>& events() {
    static std::vector<Projectile_Base::zd_Event> e;
    return e;
}

}  // namespace

Projectile_Base::Projectile_Base(const reflx::View& values, const char* className) {
    // The fields 0x10045C80 registers (its stimulus lists aren't read: nothing reads them for a
    // bullet)
    (void)className;
    Tuning t(values, kClassName);
    speedByLifeTime_ = curveGet(t.key("m_ProjectileSpeed_ByLifeTime"));
    visual_ = t.key("m_ProjectileVisual");
    desactivateAtSpawnEffect_ = t.b("m_AutomaticDesactivateAtSpawnEffect");
    autoDeleteByEffect_ = t.b("m_AutoDeleteByEffect");
    // vt+0x54 (0x10044AD0): the machine. [I] Where the engine builds it isn't traced: here, at the
    // instance's creation (as the weapons'). The thunks 0x1003D5A3, 0x100C6A20 / 0x100447C3,
    // 0x1003D59E / 0x100C6A1B reach vt+0x74, vt+0x6C / +0x70, vt+0x64 / +0x68 (nothing)
    machine_.stateAdd(kRoot, -1);
    machine_.stateAdd(kLaunch, kRoot, [this](f32) { launchEnter(); });
    machine_.stateAdd(kFlight, kRoot, [this](f32) { flightEnter(); }, {}, [this](f32 dt) { flightUpdate(dt); });
    machine_.stateAdd(kImpact, kRoot, [this](f32) { impactEnter(); });
    machine_.transitionAdd(kRoot, kFlight, kLaunch);  // 0x10013F90(6, 7): event 6 → 7
    machine_.transitionAdd(kRoot, kImpact, kFlight);  // event 7 → 8
}

void Projectile_Base::zd_Start() {
    // 0x10045BC0 -> 0x100143D0
    machine_.start();
}

void Projectile_Base::zd_Update(f32 dt) {
    // 0x10251910: vt+0x48 (0x1019F8A0: nothing), vt+0x4C (0x100447D0: the machine's tick,
    // 0x10014800), vt+0x50 (nothing)
    machine_.tick(dt);
}

void Projectile_Base::launch(Weapon_Entity& weapon, const zd_WeaponPafRecord& record) {
    // 0x10045260
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const AttackType& attack = weapon.shotAttack();  // WE+0x570
    weaponType_ = weapon.weaponType();               // +0x1F4, +0x14C
    owner_ = weapon.owner();                         // +0x190
    damageCurve_ = attack.damageCoefByDistance;      // +0x19C
    projectileType_ = weapon.projectileType();       // +0x194
    distanceMax_ = damageCurve_ ? ai.MTH_FloatCurveMaxXGet(damageCurve_) : 1.0f;  // +0x148
    // +0x210 = the attack's +0x40 (the press's critical, WE+0x1F0, for the primary attack) + its
    // m_Damage_Normal; +0x214 its m_Damage_PenetrationPercentReductionAfterFirst; +0x218 = +0x210;
    // +0x21C its m_PhysicsImpulse
    damage_ = weapon.criticalBonus() + attack.damageNormal;
    reduction_ = attack.penetrationReduction;
    damage2_ = damage_;
    impulse_ = attack.physicsImpulse;
    ignored_ = weapon.holderObject();  // (WE+0x4D0's reference, kept)
    launchDir_ = weapon.bulletDir();   // +0x114 = WE+0x5BC
    // (+0x138 = WE vt+0x124: 0x100538F0, the null vector, not kept)
    dir_ = launchDir_;                 // +0x120
    // The impact effect: its own, else the weapon's m_Effect_Obj (+0x104)
    if (!effect_) effect_ = weapon.effectTemplate();
    start_ = object->zd_PosGet();      // +0x12C
    // (the weapon's list at +0x5B0, copied with its first entry into +0x1FC: empty, only the
    // weapon's constructor and copy write it)
    weapon.object->zd_MatrixGetM44(&weaponMatrix_);  // +0x150: the entity object's vt+0x3C
    life_ = 0.0f;                      // +0x110
    if (speedByLifeTime_) {
        lifeMax_ = ai.MTH_FloatCurveMaxXGet(speedByLifeTime_);    // +0x10C
        speed_ = ai.MTH_FloatCurve(speedByLifeTime_, life_);       // +0x108
    }
    dir_ = launchDir_;
    record_ = record;                  // +0x1A4 (0x1003BDE0)
    zd_EventRecord({false, object, start_, dir_, speed_, life_, record.order});
}

f32 Projectile_Base::damageFactor(f32 distance) const {
    // 0x100447F0
    if (distance == -1.0f) distance = travelled2_;
    if (damageCurve_) return g_AIFunctionTable->MTH_FloatCurve(damageCurve_, distance);
    return 1.0f;
}

void Projectile_Base::flightEnter() {
    // 0x10044970: m_ProjectileVisual duplicated at the projectile (OBJ_DuplicatePosSet, its
    // reference kept), applied and rendered; the sound kit (class 0x16, +0x94) and its helper's
    // play of its item 1 ([I] not mirrored: the bullet has no kit)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (zd_OBJ* tpl = visual_ ? g_ai_EngineInterface->zd_ObjectGet(visual_) : nullptr) {
        const core::Vec3 p = object->zd_PosGet();
        visualObject_ = ai.OBJ_DuplicatePosSet(tpl, &p);
        ai.OBJ_ControlApplySet(visualObject_, 1);
        ai.OBJ_ControlRenderSet(visualObject_, 1);
    }
    soundKit_ = ai.OBJ_MDFGet(object, 0x16, 0);
}

void Projectile_Base::flightUpdate(f32 dt) {
    // 0x10044860: the life time and the speed at it; past the speed curve's last x, event 7 queued
    // (0x100144C0); the visual (+0x68's copy) at the projectile (its vt+0x1C)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    life_ = dt + life_;
    speed_ = ai.MTH_FloatCurve(speedByLifeTime_, life_);
    if (0.0f < lifeMax_ && lifeMax_ < life_) machine_.post(kFlight);
    if (visualObject_) {
        const core::Vec3 p = object->zd_PosGet();
        visualObject_->zd_PosSet(&p);
    }
}

void Projectile_Base::end() {
    // vt+0x84 (0x10044840). [I] Not mirrored: the projectiles mirrored override it
}

void Projectile_Base::zd_EventRecord(const zd_Event& e) { events().push_back(e); }

std::vector<Projectile_Base::zd_Event> Projectile_Base::zd_EventsTake() {
    std::vector<zd_Event> e = std::move(events());
    events().clear();
    return e;
}

}  // namespace rabbids
