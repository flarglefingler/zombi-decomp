#pragma once

#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"
#include "Rabbids/Audio/SoundPlayers.h"

// The projectile classes of the weapons, below rabbids::Projectile_Base (Projectile_Base.h):
//   Projectile_Ray        the shot whose impact is decided at the press (the fire-arms' bullet and the arrow's base)
//   Projectile_Bullet     a fire-arm's bullet (a Projectile_Ray with its own registration)
//   Projectile_Arrow      the crossbow's bolt (a Projectile_Ray that flies to its paf record)
//   Projectile_Throwing   a thrown projectile, a MOTION body that flies by itself (the base of Projectile_SentFromHand)
// Was: projectile_ray.h, projectile_bullet.h, projectile_arrow.h, projectile_throwing.h.
// Specified by docs/gameplay/firearms.md 4.3 and docs/gameplay/zombie_types.md 5.3; the .cpp has the code.

namespace Rabbids {

// rabbids::Projectile_Ray (hash 0xC0A42534, size 0x240, registration 0x1004D190, vtable
// 0x1031F640; base rabbids::Projectile_Base): a projectile whose impact is decided at the press, a
// fire-arm's bullet. It flies toward its paf record and impacts as soon as the record is a real one
// (an entity, a distance or a material), after its order × m_TimerPenetratingNextImpactBeforeDead
// for the objects behind the first: on its first update (ProjectileKinds.h). Its impact makes
// the weapon's impact effect at the record (Rabbids/Weapons/Projectiles/Effect_Base.h), which sends the paf.
// docs/gameplay/firearms.md 4.3.
class Projectile_Ray : public Projectile_Base {
public:
    static constexpr const char* kClassName = "rabbids::Projectile_Ray";

    Projectile_Ray(const reflx::View& values, const char* className);
    explicit Projectile_Ray(const reflx::View& values) : Projectile_Ray(values, kClassName) {}

    // vt+0x84 (0x1004BA10): the projectile and its trail destroyed (OBJ_DestroyRequest)
    void end() override;

protected:
    // vt+0x74 (0x1004CE40): event 6 (the flight) at once; the timers (+0x23C, +0x234) 0, the
    // speed at the life time, the sight along the direction (+0x120) with the object's banking
    // (vt+0x30); the trail (m_Trail_Sfx_Template) duplicated at it, applied and rendered
    void launchEnter() override;

    // vt+0x70 (0x1004CB70): the base's (0x10044860), the object moved by direction × speed × dt
    // (the trail with it); event 7 (the impact) at once when the record is real (an entity, a
    // distance above 0, a material ≥ 0) or the flight passed the damage curve's reach or the
    // record's distance, and its order is 0 or the timer reached order ×
    // m_TimerPenetratingNextImpactBeforeDead; the timer + dt
    void flightUpdate(f32 dt) override;

    // vt+0x64 (0x1004CD50): with an impact effect, the impact (0x1004CFE0) when the record is real,
    // else the end (vt+0x84); (the sound kit's item 2: [I] none for the bullet); the trail
    // destroyed
    void impactEnter() override;

    // 0x1004CFE0: the impact effect made at the record's position (OBJ_DuplicatePosSet) and applied
    // (its vt+0x58) with the offset from the start, the record, m_AutoDeleteByEffect, the owner,
    // the weapon type and this object
    void impact();

    // The reflected fields (0x1004D190)
    u32 m_Trail_Sfx_Template = 0;                    // +0x228 m_Trail_Sfx_Template (an object's key)
    f32 m_TimerPenetratingNextImpactBeforeDead = 0;  // +0x230 m_TimerPenetratingNextImpactBeforeDead

    // State
    f32 unreadTimer_ = 0;         // +0x234: set to 0 at the launch, nothing reads it
    OBJ* trail_ = nullptr;        // +0x238
    f32 penetrationTimer_ = 0;  // +0x23C: the flight's time, against order x m_TimerPenetratingNextImpactBeforeDead
};

// rabbids::Projectile_Bullet (hash 0xC93950D9, size 0x240, registration 0x1004C250, vtable
// 0x1031F4B8; base rabbids::Projectile_Ray): a fire-arm's bullet (Projectile_Bullet.obj, apply
// rank 32: its visual and a trail; m_ProjectileSpeed_ByLifeTime crv_speedbylifetime_bullet, 400
// m/s), launched once per paf record of a shot (Weapon_Entity vt+0x10C, 0x10051F40). Its launch's
// enter (vt+0x74, 0x1004C1F0) is the ray's (0x1004CE40); its .reflx's m_Cartridge_* fields aren't
// registered by the class (stale). On its first update a real record impacts: one 400 × dt step
// from the muzzle (6.7 m at 60 fps), then its impact effect, wherever the bullet is.
// docs/gameplay/firearms.md 4.3.
class Projectile_Bullet final : public Projectile_Ray {
public:
    static constexpr const char* kClassName = "rabbids::Projectile_Bullet";

    explicit Projectile_Bullet(const reflx::View& values)
        : Projectile_Ray(values.base("rabbids::Projectile_Ray"), kClassName) {}
};

// rabbids::Projectile_Arrow (0x21C35459, 0x1004C020, vtable 0x1031F390): the crossbow's
// Projectile_Ray. Its shot already has a paf record when launched. It flies to that record with
// the resource's speed curve, without a per-frame physics cast or MOTION body (0x1004BA90).
class Projectile_Arrow final : public Projectile_Ray {
public:
    static constexpr const char* kClassName = "rabbids::Projectile_Arrow";

    explicit Projectile_Arrow(const reflx::View& values);
    bool breakAtZombie() const { return m_Break_AtZombiImpact; }  // +0x4B4, read by 0x10260BAF

protected:
    void flightUpdate(f32 dt) override;  // 0x1004BA90
    void impactEnter() override;  // 0x1004BC40

private:
    f32 m_Timer_BeforeDestroyAfterImpact = 15.0f;  // +0x4B0 m_Timer_BeforeDestroyAfterImpact
    bool m_Break_AtZombiImpact = false;  // +0x4B4 m_Break_AtZombiImpact
};

// rabbids::Projectile_Throwing (size 0x2A0, registration 0x1004B300, no reflected fields; base
// rabbids::Projectile_Base): a thrown projectile, a MOTION body that flies by itself: its sound
// kit (+0x298), its sound helper and two lists (+0x270, +0x284 untracked). rabbids::Projectile_SentFromHand
// (projectile_sent_from_hand.h) is the one the data uses. docs/gameplay/zombie_types.md 5.3.
class Projectile_Throwing : public Projectile_Base {
public:
    static constexpr const char* kClassName = "rabbids::Projectile_Throwing";

    Projectile_Throwing(const reflx::View& values, const char* className)
        : Projectile_Base(values.base("rabbids::Projectile_Base"), className) {}
    explicit Projectile_Throwing(const reflx::View& values) : Projectile_Throwing(values, kClassName) {}

protected:
    // 0x1004B280: its object's custom bit 4 (OBJ_CustomBitsSet), its sound kit (+0x298, class
    // 0x16), its helper on the object's kits (0x10039B30) and the list +0x284 untracked (0x10039B10)
    void throwingReset();

    SoundInstanceList roll_;  // +0x270
    SoundInstanceList impacts_;  // +0x284
    SoundKitPlayer sounds_;
    MDF* kit_ = nullptr;  // +0x298
};

}  // namespace Rabbids
