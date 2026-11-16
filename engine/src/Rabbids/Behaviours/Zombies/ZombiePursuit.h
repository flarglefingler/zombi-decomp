#pragma once

#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"

// The zombies' pursuit behaviours: the ones that take the zombie toward something and what it does when it gets there.
//   BehaviourChase          slot 0x1D: the chase of an entity, the speed category set by the distance to it
//   BehaviourMoveAndPlay    slot 0x17: a path move to a target, then a generic action played there
//   BehaviourScriptedMove   slot 0x23: a scripted phase's move (the stance, the path move, the wait animation)
//   BehaviourPrepareAttack  slots 0x3B and 0x4D: the prepare grab and the prepare punch (one class: the slot id is
//                           the constructor's argument); the lunge played over the dodge's window, then the decision
// Was: behaviour_chase.h / behaviour_chase.cpp, behaviour_move_and_play.h / behaviour_move_and_play.cpp,
// behaviour_scripted_move.h / behaviour_scripted_move.cpp, behaviour_prepare_attack.h / behaviour_prepare_attack.cpp.
// Docs: docs/gameplay/zombies.md 4.4, 6.3.

namespace Rabbids {

class BaseEnemy_Puppet;
class BunnyActor;
class Entity;
class PlayableActor;

// Behaviour 0x1D of the zombies' table (vtable 0x10324514, prio 3, channels and blocked 0xB; the
// path move, Rabbids/Behaviours/Zombies/ZombiePathMove.h, with its own update 0x100A0B90): the chase of an
// entity. Each frame after the path move's update, its detection slot's chase flag (0x10258C20)
// and the puppet's speed category by the distance to the target: 2 within m_AggressiveRadius (6 m),
// 1 beyond m_NormalRadius (8 m), kept between; the first switch to 2 plays its voice item 7 when
// it's off the target's screen (chaseVoiceAt). Failed without a target entity. docs/gameplay/zombies.md 4.4, 6.3.
class BehaviourChase final : public BehaviourPathMove {
public:
    BehaviourChase() : BehaviourPathMove(kBehaviourChase) {}

    // 0x100A0B90
    i32 update(f32 dt, bool abort) override;

private:
    void chaseVoiceAt(BunnyActor& owner, Entity& target, BaseEnemy_Puppet& puppet);
};

// Behaviour 0x17 of the zombies' table (constructor 0x100AA410, 0x320 bytes, vtable 0x103262C0;
// prio 2, channels 0x13, blocked 0x12; base the path move, Rabbids/Behaviours/Zombies/ZombiePathMove.h; ours: the
// class's name isn't known): a path move to the command's target, then a generic action played
// there (+0x304), facing a given sight (+0x310: the puppet's pending sight, +0xD4) or the command's
// own orientations; a sound item (+0x30C) at the start. Its phase (+0x300): 1 moving, 2 arrived,
// 3 playing. The brain's back-off takes it for its random reposition (docs/gameplay/zombies.md 4.4),
// and the scripted phases' move is one (Rabbids/Behaviours/Zombies/ZombiePursuit.h).
class BehaviourMoveAndPlay : public BehaviourPathMove {
public:
    explicit BehaviourMoveAndPlay(i32 id = kBehaviourMoveAndPlay) : BehaviourPathMove(id) {}

    // 0x100AA870(command, speed category, generic, sound item, sight): the path move's (run when
    // the category isn't 0), the generic action, the sound item, the sight
    void configure(const EntityCommand& command, i32 speedCategory, i32 generic, i32 soundItem, Gear::Vec3 sight);

    // 0x100AA610: the path move's enter (0x100A77E0), phase 1, the sound item (0x10274E90)
    void enter(bool resumed) override;

    // 0x100AA6B0
    i32 update(f32 dt, bool abort) override;

    // 0x100AA670: the path move's exit; the generic action stopped (0x1025BFE0) when it was playing,
    // unless kept (+0x31C)
    void exit(bool aborted) override;

    i32 phase() const { return phase_; }

protected:
    // 0x100AA4D0: the sight held: without one (+0x310 zero) a command with the given one's
    // orientations submitted, else the puppet's pending sight (+0xD4)
    void face();

    i32 phase_ = 0;             // +0x300
    i32 generic_ = -1;          // +0x304
    i32 kitAction_ = -1;        // +0x308
    i32 soundItem_ = -1;        // +0x30C
    Gear::Vec3 sight_;          // +0x310
    bool keepGeneric_ = false;  // +0x31C
};

// Behaviour 0x23 of the zombies' table (constructor 0x100AD9F0, 0x330 bytes, vtable 0x103263A4;
// prio 3, channels 3, blocked 2; base the move-and-play, Rabbids/Behaviours/Zombies/ZombiePursuit.h): a
// scripted phase's move (the brain's state 0xA): the puppet in the phase's stance, a path move to
// its destination at its speed, then its wait animation. Its fields: +0x320 the phase's index,
// +0x324 the stance, +0x328 the ragdoll. docs/gameplay/zombies.md 4.4.
class BehaviourScriptedMove final : public BehaviourMoveAndPlay {
public:
    BehaviourScriptedMove() : BehaviourMoveAndPlay(kBehaviourScriptedMove) {}

    // 0x100ADED0(command, speed category, animation, stance, ragdoll, sight, phase): the
    // move-and-play's (no sound item), the phase, the stance, the ragdoll
    void configure(const EntityCommand& command, i32 speedCategory, i32 animation, i32 stance, bool ragdoll,
                   Gear::Vec3 sight, u32 phase);

    // 0x100ADA60
    void enter(bool resumed) override;

    // 0x100ADD30
    i32 update(f32 dt, bool abort) override;

    // 0x100ADC50: the move-and-play's exit, the channel 4 back (unless the phase cuts on a hit),
    // the steering's +0x1B4 cleared
    void exit(bool aborted) override;

private:
    u32 phaseIndex_ = 0;    // +0x320
    i32 stance_ = 0;        // +0x324
    bool ragdoll_ = false;  // +0x328
};

// Behaviours 0x4D and 0x3B of the zombies' table, the prepare punch and the prepare grab (one class,
// constructor 0x100AA910, 0x340 bytes, on the path move 0x100A68F0: vtables 0x10324680 and
// 0x10326310; prio 3, channels 0x13, blocked 0x12): the lunge's generic action played at the rate
// that makes it last the dodge's window, the zombie facing its target and turning at
// m_PrepareGrab_RotationSpeedCoeffCurve's rate; at the window's end the dodge is decided by its
// type (the distance, the angle, the push) and the target's line of sight and slots: connected (1)
// or avoided (2). The grab's avoided case plays the miss and sets the cool-down before it ends.
// docs/gameplay/zombies.md 4.4.
class BehaviourPrepareAttack final : public BehaviourPathMove {
public:
    explicit BehaviourPrepareAttack(i32 id) : BehaviourPathMove(id) {}

    // vt+0x34 (0x100AB990): the target (its object's reference), the generic action, the variant,
    // the dodge's type, window, prompt start, distance, angle (degrees), height and debug display
    void configure(const Entity* target, i32 generic, i32 variant, i32 avoidType, f32 window, f32 qteStart,
                   f32 distance, f32 angleDeg, f32 height, bool debug);

    // 0x100AB0B0: the generic action's length (0x1025BDF0) and the rate that fits it in the window,
    // the puppet's speed category 2, the generic action played (0x1025BF90) at that rate
    // (0x1025BF30); the timer, the prompt's and the decision's flags and the result cleared; a
    // resumed one forgets its target
    void enter(bool resumed) override;

    // 0x100AB270
    i32 update(f32 dt, bool abort) override;

    // 0x100AB170: the path move's exit (0x100A78A0), the steering's sight scale back to 1, the
    // generic action stopped (0x1025BFE0), the target's dodge window closed (0x100DF170) unless the
    // zombie crawls
    void exit(bool aborted) override;

    // Tools
    i32 result() const { return result_; }  // +0x334: 1 connected, 2 avoided
    f32 timer() const { return timer_; }    // +0x32C

private:
    // 0x100AAFA0: within the height (+0x318) and the angle (+0x314) of the zombie's sight
    bool inAngle(Gear::Vec3 zombie, Gear::Vec3 target) const;

    // vt+0x38 at the decision: the punch's nothing (0x10272340); the grab's 0x100AAC50 (avoided: the
    // miss, 0x2000007 for the variant 1 else 0x2000002, and a rage step)
    void decided(PlayableActor* target);

    // vt+0x3C once decided and the window over: the punch's 0x100AAD70 (the result); the grab's
    // 0x100AAD00 (connected: 1; avoided: the result once the miss ended, and the cool-down)
    void finish(i32* updateResult);

    OBJRef* target_ = nullptr;  // +0x300
    i32 generic_ = -1;             // +0x304
    i32 variant_ = 0;              // +0x308
    i32 avoidType_ = 0;            // +0x30C
    f32 distance_ = 0;             // +0x310
    f32 angle_ = -1;               // +0x314 (radians)
    f32 height_ = 0;               // +0x318
    bool debug_ = false;           // +0x31C
    f32 window_ = 0;               // +0x320
    f32 qteStart_ = 0;             // +0x324
    f32 duration_ = 0;             // +0x328
    f32 timer_ = 0;                // +0x32C
    bool prompted_ = false;        // +0x330
    bool decided_ = false;         // +0x331
    i32 result_ = 0;               // +0x334
    f32 rate_ = 0;                 // +0x338
};

}  // namespace Rabbids
