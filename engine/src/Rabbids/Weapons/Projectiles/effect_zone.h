#pragma once

#include "Rabbids/Weapons/Projectiles/effect_base.h"
#include "Rabbids/Library/state_machine.h"

// rabbids::Effect_Zone (hash 0x63D28A22, size 0x130, registration 0x1003DAF0, constructor
// 0x1003D460, vtable 0x1031E2F0; base rabbids::Effect_Base): an effect with a zone (its object's
// .zde, class 0x13) and the damage curves by distance a zone effect hurts with: the zombies'
// (+0xE0), the player's (+0xE8) and a turret's (+0xF0). Its machine (+0xFC / +0x100, built by
// vt+0xC 0x1003D6F0): root 5; 6 the start (update vt+0x60); 7 (enter vt+0x68, update vt+0x64);
// 8 (enter vt+0x6C, update vt+0x70); 9 (enter vt+0x74, update vt+0x78); the root's events 6, 7
// and 8 lead to 7, 8 and 9. rabbids::Effect_Explosion (effect_explosion.h) is the one the data
// uses. docs/gameplay/zombie_types.md 5.3, 6.3.
namespace rabbids {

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
    f32 zoneSize_ = 0;         // +0x128
};

}  // namespace rabbids
