#pragma once

#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Weapons/weapon_hits.h"
#include "Rabbids/Reflection/Reflection.h"

// rabbids::Effect_Base (hash 0x63850135, size 0xE0, registration 0x1003BED0; base
// rabbids::AIBasic): what a projectile's impact makes at its paf record (Rabbids/Weapons/Projectiles/projectile_ray.h):
// applied with the offset from the projectile's start, the record, the owner and the weapon type
// (its vt+0x58); its stimuli emitted; with m_AutoDeleteByEffect, it deletes the projectile when it
// goes (0x1003B810). The bullets' is rabbids::Effect_BulletImpact (effect_bullet_impact.h).
// docs/gameplay/firearms.md 4.4.
namespace Rabbids {

class Entity;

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
    virtual void apply(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner, i32 weaponType,
                       OBJ* projectile, i32 a9, bool a10);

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
    void applyBase(Gear::Vec3 offset, const WeaponPafRecord& record, bool autoDelete, Entity* owner, i32 weaponType,
                   OBJ* projectile, i32 a9, bool a10);

    // vt+0x54 (0x1003BBE0): with m_EffectType_WithBase 0, a copy of m_EffectBase_SFX_Template
    // (+0x64) at the effect's matrix, applied and rendered; with 2, a copy of each m_EffectsType
    // object except the base template
    virtual void effectsMake();

    // 0x1003B9E0: nonzero damage gains the data's type bits and damage bonuses.
    void effectsApply(u32* type, f32* damage) const;

    // The reflected fields (0x1003BED0)
    u32 m_EffectBase_SFX_Template = 0;               // +0x30 m_EffectBase_SFX_Template
    bool m_Effect_OrientationPositionFromProjectile = false;  // +0x4C m_Effect_OrientationPositionFromProjectile
    struct Stimulus {                   // rabbids::InterestPoint_Stimuli (0x14 bytes)
        i32 type = 0;
        f32 timer = 0, radius = 0;
        i32 priority = 0;
        f32 pathfindRadius = 0;
    };

    std::vector<Stimulus> m_ListStimulus_Effect;     // +0x50 m_ListStimulus_Effect
    i32 m_EffectType_WithBase = 0;        // +0x38 m_EffectType_WithBase
    struct EffectType {
        u32 type;
        u32 sfx;
        f32 damage;
    }; // rabbids::Effect_Type, 0x10 bytes

    std::vector<EffectType> m_EffectsType; // +0x3C m_EffectsType

    // State
    i32 weaponType_ = 0;                // +0x60
    u32 pafType_ = 0;                   // +0x68
    OBJRef* projectile_ = nullptr;   // +0x6C
    OBJ* sfxCopy_ = nullptr;         // +0x64: the template's copy (effectsMake)
    Entity* owner_ = nullptr;           // +0x78
    bool autoDelete_ = false;           // +0x7C
    i32 a80_ = 0;                       // +0x80
    WeaponPafRecord record_;         // +0x84
    Gear::Vec3 offset_;                 // +0xD4
};

}  // namespace Rabbids
