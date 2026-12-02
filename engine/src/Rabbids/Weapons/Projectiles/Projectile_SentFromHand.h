#pragma once

#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Weapons/Projectiles/ProjectileKinds.h"

namespace physics {
class Entity;
}

// rabbids::Projectile_SentFromHand (hash 0x23E80214, size 0x348, registration 0x1004AAC0,
// constructor 0x10049600, vtable 0x1031EF88; base rabbids::Projectile_Throwing): a projectile
// thrown by hand whose MOTION body flies it: the spitter's slime ball (Projectile_Spitter.obj).
// Launched by an actor (vt+0x7C, Projectile_Base.h) with a velocity, it gets that velocity and a
// spin at its flight's start, ends at its first contact (m_CollReaction 0; 1 after
// m_CollReact_TimerBeforeEffect, 2 once it nearly stops) or when shot (m_DeadIfShooting), and its
// impact makes its m_Effect (an Effect_Explosion: the spitter's puddle), drops its idle effect to
// the ground and sends a paf to the human puppet it touched. docs/gameplay/zombie_types.md 5.3.
namespace Rabbids {

class Projectile_SentFromHand final : public Projectile_Throwing {
public:
    static constexpr const char* kClassName = "rabbids::Projectile_SentFromHand";

    explicit Projectile_SentFromHand(const reflx::View& values);
    ~Projectile_SentFromHand() override;

    // vt+0x10 (0x1004AA20): the throwing's (0x1004B280), +0x320 = 0, +0x304 = its position, its
    // custom bit 4, and with m_DeadIfShooting the paf listener ProjectileIsPaffed_CB on its own
    // rank-0 modifier (0x100106E0)
    void reset() override;

    // vt+0x14 (0x1004A7D0): the touched object forgotten (+0x344); the impact effect (+0x104) =
    // m_Effect (0x1002F9A0); its MOTION entity (+0x334, +0x340); the interest manager (+0x33C);
    // +0x2F8 = 0; a duplicate: m_IdleFx_Template copied at its position + m_IdleFx_offset (+0x2F0),
    // fathered to it (OBJ_HieSetFather), rendered and applied
    void init() override;

    // Ours (co-op, docs/after-finishing/coop.md 12.23): its MOTION body's velocities (false without the body), and the body put at a
    // matrix with those velocities (the host's projectile, followed by a guest's copy: the object cut there, its bodies reset to it as
    // Puppet::placeObject does, then the velocities)
    bool coopMotion(Gear::Vec3& linear, Gear::Vec3& angular) const;
    void coopPlace(const Gear::Mat4& matrix, const Gear::Vec3& linear, const Gear::Vec3& angular);

protected:
    // vt+0x74 (0x1004B1F0): event 6 at once (the flight); (the statistics of weapon types 0x51,
    // 0x52 and 0x55)
    void launchEnter() override;

    // vt+0x6C (0x1004A1B0)
    void flightEnter() override;

    // vt+0x70 (0x100498B0)
    void flightUpdate(f32 dt) override;

    // vt+0x64 (0x10049E70)
    void impactEnter() override;

private:
    // 0x100495D0 -> 0x1004A410: a paf on its rank-0 modifier ends the flight (event 7 queued)
    static void projectileIsPaffed(ai::Model* instance, const DamageInfo& paf);

    // The reflected fields (0x1004AAC0)
    u32 m_IdleFx_Template = 0;                       // +0x2A0 m_IdleFx_Template
    Gear::Vec3 m_IdleFx_offset;                      // +0x2A8 m_IdleFx_offset
    // +0x2B4 m_Trajectory_Curve (vt+0x88's: [I] not mirrored, unused)
    u32 m_Trajectory_Curve = 0;
    f32 m_AngularVelocity_AxePercentBanking = 0;     // +0x2C0 m_AngularVelocity_AxePercentBanking
    f32 m_AngularVelocity_Speed = 0;                 // +0x2C4 m_AngularVelocity_Speed
    i32 m_CollReaction = 0;                          // +0x2C8 m_CollReaction
    f32 m_CollReact_TimerBeforeEffect = 0;           // +0x2CC m_CollReact_TimerBeforeEffect
    f32 m_LinearDamping = 0;                         // +0x2D0 m_LinearDamping
    f32 m_AngularDamping = 0;                        // +0x2D4 m_AngularDamping
    bool m_DeadIfShooting = false;                   // +0x2D8 m_DeadIfShooting
    u32 m_Effect = 0;                                // +0x2DC m_Effect
    f32 m_SoundImpact_DelayBetweenTwoPlay = 0;       // +0x2E4 m_SoundImpact_DelayBetweenTwoPlay
    f32 m_SoundImpact_MinSpeedbyLinearVelocity = 0;  // +0x2E8 m_SoundImpact_MinSpeedbyLinearVelocity
    f32 m_SoundRoll_MinSpeedbyAngularVelocity = 0;   // +0x2EC m_SoundRoll_MinSpeedbyAngularVelocity

    // State
    OBJ* idleFx_ = nullptr;              // +0x2F0
    bool rolling_ = false;               // +0x2F4 (the roll's sound's previous frame)
    bool rollPlaying_ = false;           // +0x2F5
    f32 soundTimer_ = 0;                 // +0x2F8
    bool impactPlayed_ = false;          // +0x2FC
    Gear::Vec3 startPosition_;           // +0x304
    f32 collTimer_ = 0;                  // +0x320
    bool stimuli_ = false;               // +0x324
    bool touched_ = false;               // +0x325
    Gear::Vec3 boxCentre_;               // +0x328
    MDF* motion_ = nullptr;              // +0x334
    bool damped_ = false;                // +0x338
    physics::Entity* entity_ = nullptr;  // +0x340
    OBJ* touchedObject_ = nullptr;       // +0x344
    bool listening_ = false;             // (the listener registered, for its removal)
};

}  // namespace Rabbids
