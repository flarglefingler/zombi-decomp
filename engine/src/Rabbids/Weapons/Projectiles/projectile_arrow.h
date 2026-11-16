#pragma once

#include "Rabbids/Weapons/Projectiles/projectile_ray.h"

// rabbids::Projectile_Arrow (0x21C35459, 0x1004C020, vtable 0x1031F390): the crossbow's
// Projectile_Ray. Its shot already has a paf record when launched. It flies to that record with
// the resource's speed curve, without a per-frame physics cast or MOTION body (0x1004BA90).
namespace rabbids {

class Projectile_Arrow final : public Projectile_Ray {
public:
    static constexpr const char* kClassName = "rabbids::Projectile_Arrow";

    explicit Projectile_Arrow(const reflx::View& values);
    bool breakAtZombie() const { return m_Break_AtZombiImpact; }  // +0x4B4, read by 0x10260BAF

protected:
    void flightUpdate(f32 dt) override;  // 0x1004BA90
    void impactEnter() override;         // 0x1004BC40

private:
    f32 m_Timer_BeforeDestroyAfterImpact = 15.0f;  // +0x4B0 m_Timer_BeforeDestroyAfterImpact
    bool m_Break_AtZombiImpact = false;      // +0x4B4 m_Break_AtZombiImpact
};

}  // namespace rabbids
