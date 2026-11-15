#pragma once

#include <vector>

#include "abi/ai_model.h"
#include "abi/handles.h"
#include "gear/math.h"
#include "rabbids/state_machine.h"
#include "rabbids/sound/sound_kit_player.h"
#include "rabbids/weapons/weapon_hits.h"
#include "rabbids/reflx/reflection.h"

// rabbids::Projectile_Base (hash 0xE75B869E, size 0x228, registration 0x10045C80, vtable
// 0x1031E8A0; base rabbids::AIBasicWithFSM): a projectile a weapon launches toward one of its paf
// records (vt+0x80, 0x10045260), flying on its speed curve, whose machine (+0x34, built by
// 0x10044AD0) goes 6 (the launch) → 7 (the flight) → 8 (the impact). The fire-arms' bullets are
// its rabbids::Projectile_Ray (projectile_ray.h). docs/gameplay/firearms.md 4.3.
namespace rabbids {

class Entity;
class Weapon_Entity;

// The attack a launch by an actor carries (vt+0x7C's 0x48 bytes by value; 0x1004D4E0 makes the
// spitter's: +0x1C and +0x34..+0x44 cleared, +0x20 DAT_10362500 = 0x3063305A). [I] Its +0x24..
// +0x30, which 0x1004D4E0 leaves as the stack had them, are 0 here: the spit's paf doesn't read
// them (docs/gameplay/zombie_types.md 5.3)
struct zd_ProjectileAttack {
    zd_MTH_tt_Curve* damageCurve = nullptr;  // +0x1C
    u32 f20 = 0x3063305Au;                   // +0x20
    f32 damageBonus = 0;                     // +0x24
    f32 reduction = 0;                       // +0x2C
    f32 impulse = 0;                         // +0x30
    f32 damage = 0;                          // +0x40
};

class Projectile_Base : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Projectile_Base";

    Projectile_Base(const reflx::View& values, const char* className);
    explicit Projectile_Base(const reflx::View& values) : Projectile_Base(values, kClassName) {}

    // vt+0x18 (0x10045BC0): the machine started (0x100143D0): its root 5, then 6
    void zd_Start() override;

    // vt+0x1C (0x10251910): vt+0x48 (nothing), vt+0x4C (0x100447D0: the machine's tick), vt+0x50
    // (nothing)
    void zd_Update(f32 dt) override;

    // vt+0x80 (0x10045260): launched by `weapon` toward `record`: the weapon type, the owner, the
    // attack's damage curve and its last x, the damage (m_Damage_Normal plus the press's critical,
    // WE+0x1F0), the penetration's reduction, the impulse, the projectile type, the direction
    // (WE+0x5BC), the impact effect (m_Effect_Obj, when it has none of its own), the start, the
    // record, the speed at life time 0
    void launch(Weapon_Entity& weapon, const zd_WeaponPafRecord& record);

    // vt+0x7C (0x10045570): launched by `actor` (null: weapon type −1, no puppet left out): weapon
    // type 10, its puppet's object left out of the rays (+0x220); the attack's damage curve,
    // +0x20, damage (+0x210, +0x218), reduction and impulse; the range (+0x148); the direction
    // normalised (+0x114, +0x120); the impact effect `effect` unless it has one (+0x104); the
    // start and the matrix (+0x12C, +0x150) from `matrix`; the velocity (+0x138); the speed at
    // life time 0; then a ray of `range` along the direction from the start (world 0, one hit,
    // its puppet left out). A hit fills the world point, normal and material; an entity
    // hit also retains its object reference and body part (0x10045570).
    virtual void launchBy(core::Vec3 dir, const core::Mat4& matrix, f32 range, const zd_ProjectileAttack& attack,
                          zd_OBJ* effect, core::Vec3 velocity, Entity* actor);

    // 0x100447F0: the damage curve (+0x19C) at a distance (−1: the distance flown, √+0x144), 1
    // without one
    f32 damageFactor(f32 distance) const;

    // What the impact effect reads (Effect_BulletImpact's apply, 0x1003C820)
    f32 damage() const { return damage_; }                // +0x210
    f32 damageAfterFirst() const { return reduction_; }   // +0x214
    f32 damage2() const { return damage2_; }              // +0x218
    f32 impulse() const { return impulse_; }              // +0x21C
    i32 weaponType() const { return weaponType_; }        // +0x14C (and +0x1F4)
    Entity* owner() const { return owner_; }              // +0x190
    f32 travelled2() const { return travelled2_; }        // +0x144: the distance flown, squared
    core::Vec3 start() const { return start_; }           // +0x12C
    bool autoDeleteByEffect() const { return autoDeleteByEffect_; }  // +0x71 m_AutoDeleteByEffect
    bool desactivateAtSpawnEffect() const { return desactivateAtSpawnEffect_; }  // +0x70

    // vt+0x84: the projectile ends without an impact effect (the effect's destructor calls it on a
    // rabbids::Projectile_Ray, 0x1003B810)
    virtual void end();

    // Tools (ZOMBI --headless --melee): the projectiles' launches and impacts since the last take
    struct zd_Event {
        bool impact = false;
        zd_OBJ* object = nullptr;
        core::Vec3 position, dir;
        f32 speed = 0, life = 0;
        i32 order = 0;
        bool flight = false;  // tools: the crossbow's moving bolt, one sample per update
        core::Vec3 velocity;  // tools: a weapon launch's +0x138 (WE vt+0x124; zero for the guns)
    };

    static std::vector<zd_Event> zd_EventsTake();

protected:
    // The machine's states (0x10044AD0): 5 the root; 6 the launch (enter vt+0x74); 7 the flight
    // (enter vt+0x6C, update vt+0x70); 8 the impact (enter vt+0x64, update vt+0x68: nothing); the
    // root's transitions: event 6 → 7, event 7 → 8
    // vt+0x74 (0x10044AC0). [I] Not mirrored: the projectiles mirrored override it
    virtual void launchEnter() {}

    // vt+0x6C (0x10044970): the visual (m_ProjectileVisual: duplicated at the projectile, applied,
    // rendered) and the sound kit (class 0x16): item 1, tracked at +0xDC.
    virtual void flightEnter();

    // vt+0x70 (0x10044860): the life time (+0x110) + dt, the speed (+0x108) its curve's there; past
    // the curve's last x (+0x10C), event 7 queued; the visual follows the projectile
    virtual void flightUpdate(f32 dt);

    // vt+0x64 (0x10044910): the impact effect (0x10044F30); the sound kit's list +0xDC stopped
    // before the visual (+0x68's copy) and the projectile are destroyed
    // (OBJ_DestroyRequest). The bullet overrides it (projectile_ray.h)
    virtual void impactEnter();

    // 0x10044F30: the impact effect (+0x104): an Effect_Explosion's (0x10043F50, class 0xAFDED677;
    // not for weapon types 0x52 / 0x55 when 0x10044CC0 reports water) copied at the projectile with its sight
    // and banking, before the speed curve's end (+0x10C 0 or the life +0x110 under it), applied
    // (its vt+0x58) with the offset from the record's position to the owner's (the direction
    // without an owner), the record, m_AutoDeleteByEffect, the owner, the weapon type and this
    // object, then started (vt+0x7C); another effect object copied at the projectile's matrix,
    // applied and rendered
    void impactEffectSpawn();
    bool inWater() const;  // 0x10044CC0: MOTION floating zone, else a water-mask ray
    static void zd_EventRecord(const zd_Event& e);

    // The reflected fields (0x10045C80)
    zd_MTH_tt_Curve* speedByLifeTime_ = nullptr;  // +0x60 m_ProjectileSpeed_ByLifeTime
    u32 visual_ = 0;                              // +0x68 m_ProjectileVisual (an object's key)
    bool desactivateAtSpawnEffect_ = false;       // +0x70 m_AutomaticDesactivateAtSpawnEffect
    bool autoDeleteByEffect_ = false;             // +0x71 m_AutoDeleteByEffect
    struct zd_ImpactStimulus {
        i32 type = 0;
        f32 timer = 0;
        f32 radius = 0;
        i32 priority = 0;
        f32 pathRadius = 0;
    };

    std::vector<zd_ImpactStimulus> impactStimuli_;  // +0x74, consumed by 0x100498B0
    // +0x84 m_ListStimulus_Start: no reader in these projectile classes (firearms.md 8.5).

    // State
    zd_StateMachine machine_;                 // +0x34
    zd_OBJ* visualObject_ = nullptr;          // +0x68's copy (FUN_1000B810's reference)
    zd_MDF* soundKit_ = nullptr;              // +0x94
    zd_SoundKitPlayer flightSounds_;         // +0x98
    zd_SoundInstanceList flightLoop_;        // +0xDC
    zd_OBJ* effect_ = nullptr;                // +0x104: the impact effect's template
    f32 speed_ = 0;                           // +0x108
    f32 lifeMax_ = 0;                         // +0x10C: the speed curve's last x
    f32 life_ = 0;                            // +0x110
    core::Vec3 launchDir_;                    // +0x114
    core::Vec3 dir_;                          // +0x120
    core::Vec3 start_;                        // +0x12C
    f32 travelled2_ = 0;                      // +0x144
    f32 distanceMax_ = 1;                     // +0x148: the damage curve's last x
    i32 weaponType_ = 0;                      // +0x14C (+0x1F4)
    core::Mat4 weaponMatrix_ = core::Mat4::identity();  // +0x150: the weapon's object's
    Entity* owner_ = nullptr;                 // +0x190
    u32 projectileType_ = 0;                  // +0x194
    zd_MTH_tt_Curve* damageCurve_ = nullptr;  // +0x19C
    zd_WeaponPafRecord record_;               // +0x1A4
    zd_OBJ* ignored_ = nullptr;               // the weapon's +0x4D0 (the holder's first-person puppet); +0x220
    u32 attackF20_ = 0;                       // +0x1A0 (the attack's +0x20)
    core::Vec3 velocity_;                     // +0x138: a launch by an actor's
    f32 damage_ = 0;                          // +0x210
    f32 reduction_ = 0;                       // +0x214
    f32 damage2_ = 0;                         // +0x218
    f32 impulse_ = 0;                         // +0x21C
};

}  // namespace rabbids
