#pragma once

#include "gear/math.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x4B (vtable 0x1031AC50, 0x2C bytes, made by 0x100D8650; prio 5, channels 0x13,
// blocked 0x32): the vault over a low obstacle (rabbids::ObstacleLow, the use's case 4). It lowers
// the weapon and walks the player to the stand point 0.5 m before the obstacle's point, turning
// the sight and the look toward it as the weapon goes down; then it asks for the obstacle's
// generic action (JumpOver 0xE8, ClimbOver 0xE9), whose magic box moves the player (the puppet's
// root motion), with the obstacle's own collision and the head sphere off, the yaw input coming
// back after 20 % of the action. docs/player.md, Vault and ladders.
namespace rabbids {

class ObstacleLow;

class zd_BehaviourObstacle final : public zd_Behaviour {
public:
    explicit zd_BehaviourObstacle(ObstacleLow* obstacle = nullptr) : obstacle_(obstacle) {}
    i32 id() const override { return 0x4B; }
    void enter(bool resumed) override;        // 0x100F6EF0
    i32 update(f32 dt, bool abort) override;  // 0x100FC960
    void exit(bool aborted) override;         // 0x100F9100

private:
    i32 walkIn(f32 dt);   // state 0
    i32 vault(f32 dt);    // state 1

    i32 state_ = 0;                  // +8: 0 the walk-in, 1 the vault
    ObstacleLow* obstacle_ = nullptr;  // +0xC
    core::Vec3 lookStart_;           // +0x10
    core::Vec3 sightStart_;          // +0x1C
    f32 moveBlend_ = 0;              // +0x28: written, never read
};

}  // namespace rabbids
