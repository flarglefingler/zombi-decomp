#pragma once

#include <vector>

#include "rabbids/effect_base.h"

// rabbids::Effect_BulletImpact (hash 0x7FD9CC58, size 0x130, registration 0x1003CBA0, vtable
// 0x1031E158; base rabbids::Effect_Base): a bullet's impact (Effect_BulletImpact.obj, the
// Browning's m_Effect_Obj): the damage with the order's reduction and the distance curve, the paf
// (0x101 for a pistol) sent to what the record hit with its body part, the impact's visual and
// sound asked of the SFX manager, then gone after m_BulletImpact_LifeTimeMax. docs/gameplay/
// firearms.md 4.4, 5.
namespace rabbids {

class Effect_BulletImpact final : public Effect_Base {
public:
    static constexpr const char* kClassName = "rabbids::Effect_BulletImpact";

    explicit Effect_BulletImpact(const reflx::View& values);

    // vt+0x1C (0x10251910): vt+0x48 (nothing), vt+0x4C (0x1003C290: past m_BulletImpact_LifeTimeMax,
    // OBJ_DestroyRequest; the life time + dt), vt+0x50 (nothing)
    void zd_Update(f32 dt) override;
    // vt+0x58 (0x1003C820)
    void apply(core::Vec3 offset, const zd_WeaponPafRecord& record, bool autoDelete, Entity* owner, i32 weaponType,
               zd_OBJ* projectile, i32 a9, bool a10) override;

    // Tools (zd_player --melee): the SFX manager's requests (0x1028E1F0, not mirrored yet) since the
    // last take: the object hit, the point, the normal, the material, the weapon type
    struct zd_SfxRequest {
        zd_OBJ* object = nullptr;
        core::Vec3 position, normal;
        u32 material = 0;
        i32 weaponType = 0;
    };
    static std::vector<zd_SfxRequest> zd_SfxRequestsTake();

private:
    // 0x1003C2E0: the target (the record's entity's object, its puppet's, or what a ray from the
    // point finds) and its body, the paf
    void target(core::Vec3 offset, f32 impulse);

    // The reflected fields (0x1003CBA0)
    f32 lifeTimeMax_ = 0;  // +0xE0 m_BulletImpact_LifeTimeMax
    f32 shootImpulse_ = 0; // +0xE4 m_Effect_ShootImpulse (overwritten by the impulse applied)
    // State
    f32 life_ = 0;         // +0xE8
    f32 damage_ = 0;       // +0x11C
    f32 damage2_ = 0;      // +0x120
    f32 factor_ = 1;       // +0x124: the damage curve at the record's distance
    i32 weaponType2_ = 0;  // +0x12C
};

}  // namespace rabbids
