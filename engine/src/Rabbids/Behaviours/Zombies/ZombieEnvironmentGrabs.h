#pragma once

#include "Abi/Handles.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Behaviours/BehaviourManager.h"
#include "Rabbids/Behaviours/ActionBehaviours.h"

// ZombieEnvironmentGrabs: the grabs that a place shapes, and the zombie's freeze during the finishing blow.
//   BehaviourEnvironmentGrab  (base, no slot) the pair of phases the two grabs below share: the zombie's and the
//                             player's paired actions started together, the bite, the feeding
//   BehaviourCrouchGrab       (slot 0x52) a standing zombie grabs a player in a crouch area
//   BehaviourLadderGrab       (slot 0x5C) a zombie grabs a player on a ladder (from the top, below or the middle)
//   BehaviourFinishHimFreeze  (slot 0x59) the zombie held still while the player's finishing blow runs
// The grab-bite (slot 0x39) and the zombie's paired action (slot 0x3D) are in ZombieGrabs.h. ZombieGrabs.cpp is built
// with -ffp-contract=off, ZombieEnvironmentGrabs.cpp is not (the old grab file was split in two on purpose in wave 4.1c).
//
// Was: behaviour_environment_grab.h / behaviour_environment_grab.cpp, behaviour_finish_him_freeze.h /
// behaviour_finish_him_freeze.cpp.
// Specified by docs/gameplay/zombies.md 4.4 (the crouch-area and ladder grabs), docs/gameplay/melee.md 6 (the freeze).

namespace Rabbids {

class Actor;
class Entity;
class PlayableActor;

// The paired phases shared by the crouch-area and ladder grabs (0x52 and 0x5C): each phase starts a paired action on the
// zombie (BehaviourPairedBunny) and one on the player (BehaviourPairedPlayer) with the same generic action, on the next
// update of the managers, and the next phase waits for the zombie's to end. They aim at a fixed frame (`frame_`: the
// crouch area's or the ladder's last rung) instead of the partner's bone. Subclasses own their phase numbers (`phase_`).
class BehaviourEnvironmentGrab : public Behaviour {
public:
    void targetSet(const Entity* target);

protected:
    PlayableActor* player() const;

    // Starts both paired actions of a phase (0x100A1920 / 0x100A1970 and 0x100A3360): `reference` is the reference
    // bone (0..3), `zombieAlign` and `playerAlign` the alignment modes (BehaviourPairedAction::AlignMode), the scales
    // those of the actions' vertical root motion
    void pair(PlayableActor& player, i32 generic, i32 reference, i32 zombieAlign, i32 playerAlign, bool playerDone,
              f32 zombieScale = 1.0f, f32 playerScale = 1.0f);

    // Ends the pair: the zombie's killed unless it has ended, both handles dropped; `releasePlayer` also starts a
    // paired action with no partner on a live player (it fails at once and lets the grab go, as BehaviourGrab::exit)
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

// Behaviour 0x52 of the zombies' table: the crouch-area grab (enter 0x100A3810, update 0x100A3C50, stop 0x100A39F0).
// The zombie's soft sphere shrinks to 80% for the grab; the pairs play the grab (by the actors' facing and the side
// of the area the zombie stands), the struggle and the bite or the escape. docs/gameplay/zombies.md 4.4.
class BehaviourCrouchGrab final : public BehaviourEnvironmentGrab {
public:
    i32 id() const override { return kBehaviourCrouchGrab; }
    void enter(bool resumed) override;        // 0x100A3810
    i32 update(f32 dt, bool abort) override;  // 0x100A3C50
    i32 stop(i32 reason) override;            // 0x100A39F0

private:
    // The phases (`phase_`), in order
    enum Phase : i32 {
        kPhaseStart = 1,           // picks the grab's action, starts the first pair
        kPhaseWaitPlayerPair = 2,  // waits for the player's pair to run and the player to keep its weapon lowered
        kPhaseStruggleStart = 3,   // the first pair has ended: the struggle pair starts
        kPhaseOutcome = 4,         // the struggle has ended: the escape (spared) or the bite pair starts
        kPhaseEscaped = 5,         // the escape pair has ended: the zombie is pushed back, done
        kPhaseBite = 6,            // the bite pair runs: the bite on its hit or end, then the feeding
        kPhaseFeed = 7             // the zombie feeds on the dead player
    };

    Gear::Vec3 center_;
    f32 radius_ = -1.0f;
    bool opposite_ = false;
    bool struggleStarted_ = false;  // +0x5D, set when phase 3 starts the struggle pair
};

class BehaviourLadderGrab final : public BehaviourEnvironmentGrab {
public:
    enum Kind { kTop, kBottomRight, kBottomLeft, kMiddle };
    i32 id() const override { return kBehaviourLadderGrab; }
    void kindSet(Kind kind) { kind_ = kind; }  // 0x100A5CC0
    void enter(bool resumed) override;        // 0x100A4800
    i32 update(f32 dt, bool abort) override;  // 0x100A4D90
    void exit(bool aborted) override;         // 0x100A4B30

private:
    // The phases (`phase_`), in order
    enum Phase : i32 {
        kPhaseBegin = 1,        // waits for the player's climb to reach the grab's moment, starts the first pair
        kPhaseFirstPair = 2,    // the first pair runs; its end starts the second
        kPhaseSecondPair = 3,   // the second pair runs; its end starts the pair that spares or kills
        kPhaseSparedPair = 4,   // the pair of the spared player runs (the middle grab's fall hurts here)
        kPhaseKillingPair = 5,  // the killing pair runs: the bite on its hit signal or at its end, then the feeding
        kPhaseFeed = 6          // the zombie feeds on the dead player
    };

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
    i32 id() const override { return kBehaviourFinishHimFreeze; }  // 0x10091450

    // 0x100916B0: the time 0, the slow-down 0.1 s, the speed the action plays at now (0x1025BD40:
    // the puppet's +0xFC, 1 without a puppet), at least 0.01
    void enter(bool resumed) override;

    // 0x100919D0: the puppet's current action's speed (0x1025BF00) from that speed down to 0.01 by
    // time / 0.1 (at most 1); 3 when aborted, else 0; the time counted after
    i32 update(f32 dt, bool abort) override;

    // 0x10091760: the current action's speed back
    void exit(bool aborted) override;

private:
    static constexpr f32 kSlowDownTime = 0.1f;  // the slow-down's duration (+0xC)
    static constexpr f32 kStoppedSpeed = 0.01f;  // the speed it is slowed to: the action never quite stops

    f32 time_ = 0;                      // +8
    f32 duration_ = kSlowDownTime;      // +0xC
    f32 speed_ = 0;                     // +0x10
};

}  // namespace Rabbids
