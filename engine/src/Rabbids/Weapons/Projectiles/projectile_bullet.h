#pragma once

#include "Rabbids/Weapons/Projectiles/projectile_ray.h"

// rabbids::Projectile_Bullet (hash 0xC93950D9, size 0x240, registration 0x1004C250, vtable
// 0x1031F4B8; base rabbids::Projectile_Ray): a fire-arm's bullet (Projectile_Bullet.obj, apply
// rank 32: its visual and a trail; m_ProjectileSpeed_ByLifeTime crv_speedbylifetime_bullet, 400
// m/s), launched once per paf record of a shot (Weapon_Entity vt+0x10C, 0x10051F40). Its launch's
// enter (vt+0x74, 0x1004C1F0) is the ray's (0x1004CE40); its .reflx's m_Cartridge_* fields aren't
// registered by the class (stale). On its first update a real record impacts: one 400 × dt step
// from the muzzle (6.7 m at 60 fps), then its impact effect, wherever the bullet is.
// docs/gameplay/firearms.md 4.3.
namespace Rabbids {

class Projectile_Bullet final : public Projectile_Ray {
public:
    static constexpr const char* kClassName = "rabbids::Projectile_Bullet";

    explicit Projectile_Bullet(const reflx::View& values)
        : Projectile_Ray(values.base("rabbids::Projectile_Ray"), kClassName) {}
};

}  // namespace Rabbids
