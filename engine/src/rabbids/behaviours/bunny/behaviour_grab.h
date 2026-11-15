#pragma once

#include "abi/handles.h"
#include "rabbids/behaviours/behaviour.h"
#include "rabbids/behaviours/behaviour_manager.h"

// Behaviour 0x39 of the zombies' table, the grab-bite (constructor 0x100A19C0, 0x8C bytes, vtable
// 0x1032611C, factory 0x10091110; prio 4, channels 0, blocked 0xB7; the brain's transition into
// its state 0x14 starts it, 0x100B0510): a phase machine of paired actions (behaviour 0x3D) on the
// zombie and the player, each phase waiting for the zombie's to end. The grab (0x200001; aiming
// 0x200009; a crawler's 0x200005 / 0x20000A; in a crouch area 0x200022), for a crawler the struggle
// (0x200018 / 0x200044 ...: a press in time throws it off, 0x200014, and kills it), else the bite
// (0x20000B; lethal 0x20000C, the jammer's 0x20001B), whose hit (the zombie's signal list 1001, or
// its end) takes m_DamageFirstattack, or all the health when lethal; over a dead player the zombie
// feeds (behaviour 0x3E, 0x20000F). docs/gameplay/zombies.md 4.4.
namespace rabbids {

class Actor;
class Entity;
class PlayableActor;

class zd_BehaviourGrab final : public zd_Behaviour {
public:
    i32 id() const override { return 0x39; }

    // 0x100AE6F0: the target (its object's reference; none, 0x100B0510 passes it for a dead one)
    void configure(const Entity* target);

    // 0x100A1BD0
    void enter(bool resumed) override;

    // 0x100A20A0: 3 aborted; 2 without the target or its playable actor; the phase's step
    i32 update(f32 dt, bool abort) override;

    // 0x100A1E80
    void exit(bool aborted) override;

private:
    // 0x100A1920 (the zombie, the default class rabbids/behaviours/bunny/behaviour_paired_bunny.h) / 0x100A1970
    // (the player, rabbids/behaviours/player/behaviour_paired_player.h): the actor's table's 0x3D (0x1025D300) or the
    // default; 0x100A3360(generic, partner, update, 0, align, the identity, done); started at once
    // (0x10253F60), its handle kept in `keep` or dropped
    void pair(Actor& on, bool zombie, Actor& partner, i32 generic, u32 update, i32 align, bool done,
              zd_BehaviourHandle* keep);

    // 0x100A3440: the bite, once (+0x18)
    void bite(Actor& player);

    zd_OBJRef* target_ = nullptr;  // +8
    zd_BehaviourHandle paired_;    // +0x10: the zombie's paired action of the phase
    i32 phase_ = 1;                // +0x14
    bool bitten_ = false;          // +0x18
    bool thrownOff_ = false;       // +0x19: the struggle's press came in time
    bool struggle_ = false;        // +0x1A
    bool bites_ = false;           // +0x1B: the bite takes health
    bool lethal_ = false;          // +0x1C
    bool crouchArea_ = false;      // +0x1D: the player was in a crouch area
    bool prompt_ = false;          // +0x61: the struggle's prompt is up
};

}  // namespace rabbids
