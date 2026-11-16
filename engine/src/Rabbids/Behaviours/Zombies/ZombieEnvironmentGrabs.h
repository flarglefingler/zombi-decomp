#pragma once

#include "Abi/Handles.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Behaviours/BehaviourManager.h"
#include "Rabbids/Behaviours/ActionBehaviours.h"

// ZombieEnvironmentGrabs (header): BehaviourEnvironmentGrab, BehaviourCrouchGrab, BehaviourLadderGrab, BehaviourFinishHimFreeze.

namespace Rabbids {

class Actor;
class Entity;
class PlayableActor;

// The paired phases shared by the crouch-area and ladder grabs (0x52 and 0x5C).
class BehaviourEnvironmentGrab : public Behaviour {
public:
    void targetSet(const Entity* target);

protected:
    PlayableActor* player() const;
    void pair(PlayableActor& player, i32 generic, i32 reference, i32 zombieAlign, i32 playerAlign, bool playerDone,
              f32 zombieScale = 1.0f, f32 playerScale = 1.0f);
    void pairStop(PlayableActor* player, bool releasePlayer);
    void bite(PlayableActor& player);  // 0x100A4570 / 0x100A5D10
    void feed();

    OBJRef* target_ = nullptr;
    BehaviourHandle zombiePair_, playerPair_;
    Gear::Mat4 frame_;
    i32 phase_ = 1;
    bool bitten_ = false;
    bool spared_ = true;
};

class BehaviourCrouchGrab final : public BehaviourEnvironmentGrab {
public:
    i32 id() const override { return 0x52; }
    void enter(bool resumed) override;        // 0x100A3810
    i32 update(f32 dt, bool abort) override;  // 0x100A3C50
    i32 stop(i32 reason) override;            // 0x100A39F0

private:
    Gear::Vec3 center_;
    f32 radius_ = -1.0f;
    bool opposite_ = false;
    bool struggleStarted_ = false;  // +0x5D, set when phase 3 starts the struggle pair
};

class BehaviourLadderGrab final : public BehaviourEnvironmentGrab {
public:
    enum Kind { kTop, kBottomRight, kBottomLeft, kMiddle };
    i32 id() const override { return 0x5C; }
    void kindSet(Kind kind) { kind_ = kind; }  // 0x100A5CC0
    void enter(bool resumed) override;        // 0x100A4800
    i32 update(f32 dt, bool abort) override;  // 0x100A4D90
    void exit(bool aborted) override;         // 0x100A4B30

private:
    i32 begin(PlayableActor& player);
    void restorePlayerCollision(PlayableActor& player);
    void fallHit(PlayableActor& player, f32 damage);
    OBJRef* ladder_ = nullptr;
    Kind kind_ = kTop;
    f32 fallDamage_ = 0.0f;
};

// Behaviour 0x59 of the zombies' table (vtable 0x10324200, 0x14 bytes; prio 5, channels 0x12,
// blocked 0x12; ours: the class's name isn't known): the zombie held still while the player's
// finishing blow runs (its brain's state 8, 0x100B7BA0): its current action slowed to a stop over
// 0.1 s; it never ends by itself (the blow's end kills the zombie, docs/gameplay/melee.md 6).
class BehaviourFinishHimFreeze final : public Behaviour {
public:
    i32 id() const override { return 0x59; }  // 0x10091450

    // 0x100916B0: the time 0, the slow-down 0.1 s, the speed the action plays at now (0x1025BD40:
    // the puppet's +0xFC, 1 without a puppet), at least 0.01
    void enter(bool resumed) override;

    // 0x100919D0: the puppet's current action's speed (0x1025BF00) from that speed down to 0.01 by
    // time / 0.1 (at most 1); 3 when aborted, else 0; the time counted after
    i32 update(f32 dt, bool abort) override;

    // 0x10091760: the current action's speed back
    void exit(bool aborted) override;

private:
    f32 time_ = 0;          // +8
    f32 duration_ = 0.1f;   // +0xC
    f32 speed_ = 0;         // +0x10
};

}  // namespace Rabbids
