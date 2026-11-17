#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Library/StateMachine.h"

// The effects a projectile's impact makes, below rabbids::AIBasic (ai::Model):
//   Effect_Base           what an impact makes at its paf record: the stimuli and the effect objects; deletes the
//                         projectile with m_AutoDeleteByEffect
//   Effect_Zone           an effect with a zone and the damage curves by distance (the base of Effect_Explosion)
//   Effect_BulletImpact   a bullet's impact: the damage, the impulse, the paf, the impact's visual and sound
// Was: effect_base.h, effect_zone.h, Effect_BulletImpact.h.
// Specified by docs/gameplay/firearms.md 4.4, 5 and docs/gameplay/zombie_types.md 5.3, 6.3; the .cpp has the code.

namespace Rabbids {

class Entity;

// rabbids::Effect_Base (hash 0x63850135, size 0xE0, registration 0x1003BED0; base
// rabbids::AIBasic): what a projectile's impact makes at its paf record (Rabbids/Weapons/Projectiles/ProjectileKinds.h):
// applied with the offset from the projectile's start, the record, the owner and the weapon type
// (its vt+0x58); its stimuli emitted; with m_AutoDeleteByEffect, it deletes the projectile when it
// goes (0x1003B810). The bullets' is rabbids::Effect_BulletImpact (effect_bullet_impact.h).
// docs/gameplay/firearms.md 4.4.
class Effect_Base : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Effect_Base";

    Effect_Base(const reflx::View& values, const char* className);
    explicit Effect_Base(const reflx::View& values) : Effect_Base(values, kClassName) {}

    // 0x1003B810: with +0x7C (the projectile's m_AutoDeleteByEffect), the projectile (+0x6C's
    // reference) ended when it's a rabbids::Projectile_Ray (its vt+0x84)
    ~Effect_Base() override;

    // vt+0x58 (Effect_Base's own isn't traced: [I] the classes mirrored override it): applied by a
    // projectile's impact with the offset from its start, its record, its m_AutoDeleteByEffect, the
    // owner, the weapon type, the projectile's object and two flags (0, 1)
    // (value80 is stored at +0x80, autoDeleteAllowed is ANDed with autoDelete into +0x7C)
    virtual void apply(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner, i32 weaponType,
                       OBJ* projectile, i32 value80, bool autoDeleteAllowed);

    // vt+0x7C: started once applied (a projectile's impact, 0x10044F30; Effect_Base's own isn't
    // traced: [I] nothing, the classes mirrored override it)
    virtual void effectStart() {}

    // +0x74: the paf's +0x2C flag, copied from the template's instance by the bullet's impact
    // (0x1004CFE0); 0 from the constructor (0x1003B609), its only other writer
    u8 pafFlag2C = 0;

protected:
    // 0x1003BA50: the base's part of the apply: the offset (+0xD4); a projectile with
    // m_AutomaticDesactivateAtSpawnEffect stopped and hidden; with
    // m_Effect_OrientationPositionFromProjectile the projectile's matrix taken (vt+0x40) and the
    // position set again; the owner (+0x78), +0x7C = autoDelete && a10, +0x80 = a9, the weapon type
    // (+0x60), the projectile's reference (+0x6C); applied and rendered; m_ListStimulus_Effect
    // emitted at its position (not following, no emitter); the record copied (+0x84); vt+0x54
    // (the decompiler's a9 is value80, its a10 is autoDeleteAllowed)
    void applyBase(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner, i32 weaponType,
                   OBJ* projectile, i32 value80, bool autoDeleteAllowed);

    // vt+0x54 (0x1003BBE0): with m_EffectType_WithBase 0, a copy of m_EffectBase_SFX_Template
    // (+0x64) at the effect's matrix, applied and rendered; with 2, a copy of each m_EffectsType
    // object except the base template
    virtual void effectsMake();

    // 0x1003B9E0: nonzero damage gains the data's type bits and damage bonuses.
    void effectsApply(u32* type, f32* damage) const;

    // The reflected fields (0x1003BED0)
    u32 m_EffectBase_SFX_Template = 0;                        // +0x30 m_EffectBase_SFX_Template
    bool m_Effect_OrientationPositionFromProjectile = false;  // +0x4C m_Effect_OrientationPositionFromProjectile

    struct Stimulus {  // rabbids::InterestPoint_Stimuli (0x14 bytes)
        i32 type = 0;
        f32 timer = 0, radius = 0;
        i32 priority = 0;
        f32 pathfindRadius = 0;
    };

    std::vector<Stimulus> m_ListStimulus_Effect;  // +0x50 m_ListStimulus_Effect
    i32 m_EffectType_WithBase = 0;                // +0x38 m_EffectType_WithBase

    struct EffectType {  // rabbids::Effect_Type, 0x10 bytes
        u32 type;
        u32 sfx;
        f32 damage;
    };

    std::vector<EffectType> m_EffectsType;  // +0x3C m_EffectsType

    // State
    i32 weaponType_ = 0;            // +0x60
    u32 pafType_ = 0;               // +0x68
    OBJRef* projectile_ = nullptr;  // +0x6C
    OBJ* sfxCopy_ = nullptr;        // +0x64: the template's copy (effectsMake)
    Entity* owner_ = nullptr;       // +0x78
    bool autoDelete_ = false;       // +0x7C
    i32 value80_ = 0;               // +0x80: the apply's value80 ([I] its meaning isn't traced)
    WeaponPafRecord record_;        // +0x84
    Gear::Vec3 offset_;             // +0xD4
};

// rabbids::Effect_Zone (hash 0x63D28A22, size 0x130, registration 0x1003DAF0, constructor
// 0x1003D460, vtable 0x1031E2F0; base rabbids::Effect_Base): an effect with a zone (its object's
// .zde, class 0x13) and the damage curves by distance a zone effect hurts with: the zombies'
// (+0xE0), the player's (+0xE8) and a turret's (+0xF0). Its machine (+0xFC / +0x100, built by
// vt+0xC 0x1003D6F0): root 5; 6 the start (update vt+0x60); 7 (enter vt+0x68, update vt+0x64);
// 8 (enter vt+0x6C, update vt+0x70); 9 (enter vt+0x74, update vt+0x78); the root's events 6, 7
// and 8 lead to 7, 8 and 9. rabbids::Effect_Explosion (effect_explosion.h) is the one the data
// uses. docs/gameplay/zombie_types.md 5.3, 6.3.
class Effect_Zone : public Effect_Base {
public:
    static constexpr const char* kClassName = "rabbids::Effect_Zone";

    Effect_Zone(const reflx::View& values, const char* className);

    // vt+0x10 (0x1003D9D0): the machine started (0x100143D0, into state 6), then vt+0x5C
    void reset() override;
    MathCurve* playerDamageCurve() const { return m_Zone_DamageByDistancePC; }

    // vt+0x1C (0x10251910): vt+0x48 (nothing), vt+0x4C, vt+0x50 (nothing)
    void update(f32 dt) override { tick(dt); }

protected:
    // vt+0x4C (0x1003D630): the machine's tick (0x10014800) once it has started
    virtual void tick(f32 dt);

    // vt+0x5C (0x1003D690): its zone (+0xF8, OBJ_MDFGet class 0x13) and the zone's size (+0x128,
    // ZDE_SizeGet)
    void zoneGet();

    // The machine's delegates (the states' vtable slots); the zone's own do nothing but vt+0x64's
    // (0x1003D670: its object destroyed)
    virtual void state6Update(f32) {}       // vt+0x60
    virtual void state7Update(f32) { destroy(); }  // vt+0x64
    virtual void state7Enter() {}           // vt+0x68
    virtual void state8Enter() {}           // vt+0x6C
    virtual void state8Update(f32) {}       // vt+0x70
    virtual void state9Enter() {}           // vt+0x74
    virtual void state9Update(f32) {}       // vt+0x78

    // 0x1003D670: OBJ_DestroyRequest on its object
    void destroy();

    // The reflected fields (0x1003DAF0)
    MathCurve* m_Zone_DamageByDistance = nullptr;        // +0xE0 m_Zone_DamageByDistance
    MathCurve* m_Zone_DamageByDistancePC = nullptr;      // +0xE8 m_Zone_DamageByDistancePC
    MathCurve* m_Zone_DamageByDistanceTurret = nullptr;  // +0xF0 m_Zone_DamageByDistanceTurret

    // State
    MDF* zone_ = nullptr;   // +0xF8
    StateMachine machine_;  // +0xFC / +0x100
    f32 zoneSize_ = 0;      // +0x128
};

// rabbids::Effect_BulletImpact (hash 0x7FD9CC58, size 0x130, registration 0x1003CBA0, vtable
// 0x1031E158; base rabbids::Effect_Base): a bullet's impact (Effect_BulletImpact.obj, the
// Browning's m_Effect_Obj): the damage with the order's reduction and the distance curve, the paf
// (0x101 for a pistol) sent to what the record hit with its body part, the impact's visual and
// sound asked of the SFX manager, then gone after m_BulletImpact_LifeTimeMax. docs/gameplay/
// firearms.md 4.4, 5.
class Effect_BulletImpact final : public Effect_Base {
public:
    static constexpr const char* kClassName = "rabbids::Effect_BulletImpact";

    explicit Effect_BulletImpact(const reflx::View& values);

    // vt+0x1C (0x10251910): vt+0x48 (nothing), vt+0x4C (0x1003C290: past m_BulletImpact_LifeTimeMax,
    // OBJ_DestroyRequest; the life time + dt), vt+0x50 (nothing)
    void update(f32 dt) override;

    // vt+0x58 (0x1003C820)
    void apply(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner, i32 weaponType,
               OBJ* projectile, i32 value80, bool autoDeleteAllowed) override;

private:
    // 0x1003C2E0: the target (the record's entity's object, its puppet's, or what a ray from the
    // point finds) and its body, the paf
    void target(Gear::Vec3 offset, f32 impulse);

    // The reflected fields (0x1003CBA0)
    f32 m_BulletImpact_LifeTimeMax = 0;  // +0xE0 m_BulletImpact_LifeTimeMax
    f32 m_Effect_ShootImpulse = 0;       // +0xE4 m_Effect_ShootImpulse (overwritten by the impulse applied)

    // State
    f32 life_ = 0;                // +0xE8
    f32 damage_ = 0;              // +0x11C
    f32 damage2_ = 0;             // +0x120
    f32 distanceFactor_ = 1;      // +0x124: the damage curve at the record's distance
    i32 impactWeaponType_ = 0;    // +0x12C: the projectile's weapon type (its +0x1F4)
};

}  // namespace Rabbids
