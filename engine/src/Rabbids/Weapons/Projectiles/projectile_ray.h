#pragma once

#include "Rabbids/Weapons/Projectiles/Projectile_Base.h"

// rabbids::Projectile_Ray (hash 0xC0A42534, size 0x240, registration 0x1004D190, vtable
// 0x1031F640; base rabbids::Projectile_Base): a projectile whose impact is decided at the press, a
// fire-arm's bullet. It flies toward its paf record and impacts as soon as the record is a real one
// (an entity, a distance or a material), after its order × m_TimerPenetratingNextImpactBeforeDead
// for the objects behind the first: on its first update (projectile_bullet.h). Its impact makes
// the weapon's impact effect at the record (Rabbids/Weapons/Projectiles/effect_base.h), which sends the paf.
// docs/gameplay/firearms.md 4.3.
namespace rabbids {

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
    u32 m_Trail_Sfx_Template = 0;          // +0x228 m_Trail_Sfx_Template (an object's key)
    f32 m_TimerPenetratingNextImpactBeforeDead = 0;       // +0x230 m_TimerPenetratingNextImpactBeforeDead

    // State
    f32 timer234_ = 0;               // +0x234
    OBJ* trail_ = nullptr;        // +0x238
    f32 timer_ = 0;                  // +0x23C
};

}  // namespace rabbids
