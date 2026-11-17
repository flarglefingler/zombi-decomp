#pragma once

#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

namespace Rabbids {

// A throwable weapon: it shows and hides its puppet's idle effects around the throw and works out the launch speed
// from the view's pitch (Weapon_Entity_Disposable.cpp).
//
// 0x1006B6E0, hash 0x23E69C3E, size 0x6E0, vtable 0x10321778. The shipped hand
// grenade, molotov and flare all use this class. docs/gameplay/throwables.md.
class Weapon_Entity_Disposable final : public Weapon_Entity {
public:
    static constexpr const char* kClassName = "rabbids::Weapon_Entity_Disposable";
    explicit Weapon_Entity_Disposable(const reflx::View& values);
    void init() override;                                             // 0x1006B640
    void shoot(i32 index, Gear::Vec3 pos, Gear::Vec3 dir) override;   // 0x1006B300
    Gear::Vec3 projectileVelocity() const override;                   // 0x1006B3F0

protected:
    void armingEnter() override;           // 0x1006B3A0
    void readyUpdate() override;           // 0x1006B4C0
    void shootingEnter(f32 dt) override;   // 0x1006B530

private:
    Gear::Vec3 directionOffset_{};       // +0x6C0
    f32 linearSpeed_ = 0;                // +0x6CC
    MathCurve* speedByAngle_ = nullptr;  // +0x6D0
    f32 launchSpeed_ = 1;                // +0x6D8, 0x1006B690
};

}  // namespace Rabbids
