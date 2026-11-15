#pragma once

#include "rabbids/behaviours/bunny/behaviour_path_move.h"

// Behaviour 0x1D of the zombies' table (vtable 0x10324514, prio 3, channels and blocked 0xB; the
// path move, rabbids/behaviours/bunny/behaviour_path_move.h, with its own update 0x100A0B90): the chase of an
// entity. Each frame after the path move's update, its detection slot's chase flag (0x10258C20)
// and the puppet's speed category by the distance to the target: 2 within m_AggressiveRadius (6 m),
// 1 beyond m_NormalRadius (8 m), kept between; the first switch to 2 plays its voice item 7 when
// it's off the target's screen (chaseVoiceAt). Failed without a target entity. docs/gameplay/zombies.md 4.4, 6.3.
namespace rabbids {

class BaseEnemy_Puppet;
class BunnyActor;
class Entity;

class zd_BehaviourChase final : public zd_BehaviourPathMove {
public:
    zd_BehaviourChase() : zd_BehaviourPathMove(0x1D) {}

    // 0x100A0B90
    i32 update(f32 dt, bool abort) override;

private:
    void chaseVoiceAt(BunnyActor& owner, Entity& target, BaseEnemy_Puppet& puppet);
};

}  // namespace rabbids
