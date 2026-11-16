#pragma once

#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Audio/sound_kit_player.h"
#include "Gear/Math/Math.h"

// PlayerMovement (header): BehaviourWalk, BehaviourRun, BehaviourStandStill, BehaviourForcedMove, BehaviourForcedMoveEnd, BehaviourUTurn, BehaviourStaminaRefill, BehaviourFatalFall.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerMovement.h                   BehaviourWalk
//   PlayerMovement.h                    BehaviourRun
//   PlayerMovement.h            BehaviourStandStill
//   PlayerMovement.h            BehaviourForcedMove, BehaviourForcedMoveEnd
//   PlayerMovement.h                  BehaviourUTurn
//   PlayerMovement.h         BehaviourStaminaRefill
//   PlayerMovement.h             BehaviourFatalFall

namespace Rabbids {

// Behaviour 0x18 (vtable 0x1031A4C0, 0x20 bytes, constructor 0x1000CD80; prio 3, channels 3,
// blocked 2): the walk. The controller's walk state starts it (resumable); it commands the move and
// the turn every frame (0x100F5A50) until something displaces it (stand-still 0x1B once stopped,
// the run, an interaction), and plays the first move's foley and the crouched breath.
// docs/player.md, Movement and Behaviours.
class BehaviourWalk final : public Behaviour {
public:
    i32 id() const override { return 0x18; }
    void enter(bool resumed) override;        // 0x100F7DF0
    i32 update(f32 dt, bool abort) override;  // 0x10100CC0
    void exit(bool aborted) override;         // 0x100F9930

private:
    f32 firstMoveTimer_ = -1;  // +8: −1 armed

    // +0xC: the crouched breath (voice 15). The constructor (0x1000CD80) makes it a tracked list
    // (one slot 0, item 0), so its instance is kept and stopped; an untracked one ({-1}, -1) would
    // play through SND_Play and never stop
    SoundInstanceList breath_{{0}, 0};
};

// Behaviour 0x2D (vtable 0x1031A5F8, 8 bytes; prio 3, channels 0x13, blocked 0x92): the run. The
// controller's run state starts it (resumable) the tick after the run event; it sets the running
// gait and asks for the rush (generic 0x2002E: 44 Weapon_Rush_Begin, then 0x2002F: 53
// Weapon_Rush_Cycle), commands the move and the turn and drains the stamina, until the gait
// changes (2) or the stamina is low (1); its exit puts the walking gait back. docs/player.md,
// Movement and Behaviours.
class BehaviourRun final : public Behaviour {
public:
    i32 id() const override { return 0x2D; }
    void enter(bool resumed) override;        // 0x100F7FD0
    i32 update(f32 dt, bool abort) override;  // 0x101027A0
    void exit(bool aborted) override;         // 0x100F9F30
};

// Behaviour 0x1B (vtable 0x1031A590, 8 bytes; prio 3, channels 1, blocked 2): stand still. The
// controller's stopped idle state (0xE) starts it on entry (resumable, without CanDo); it commands
// the actor to stay where it is and ends once there (which displaces the walk that was still
// running). docs/player.md, Behaviours.
class BehaviourStandStill final : public Behaviour {
public:
    i32 id() const override { return 0x1B; }
    i32 update(f32 dt, bool abort) override;  // 0x10104110
};

// 0x1000DF30, vtable 0x1031A4F4: consume the event's per-frame command.
class BehaviourForcedMove final : public Behaviour {
public:
    i32 id() const override { return 0x19; }
    i32 update(f32 dt, bool abort) override;

    // 0x1000E750: an interruption completes this behaviour rather than
    // leaving a resumable forced move behind after the event stops.
    i32 stop(i32 reason) override { return reason == kAborted ? kDone : reason; }
};

// 0x1000DF50, vtable 0x1031A528: the controller's completed handback.
class BehaviourForcedMoveEnd final : public Behaviour {
public:
    i32 id() const override { return 0x1A; }
    i32 update(f32, bool) override { return kDone; }  // 0x1000E9D0
};

// The U-turn, behaviour 0x2F (vtable 0x1031A660, made by 0x1000E160, 0x20 bytes; prio 4, channels
// 3, blocked 2): the V key (action 32), or a run with the stick pulled back past the run-strafe
// curve's -0.3, turns the player half a circle about the vertical in the direction of the pad's
// last turn (to the right without one, which the keyboard and mouse always give), at the
// angular speed m_UturnCurveAngularSpeed (Uturn.crv) has for the angle turned so far. The move
// input may carry the body forward once it is within about 75 degrees of the way round. It ends
// when the turn reaches pi; a pad's look stick pushed sideways lets the last step carry on past
// it. docs/player.md, The U-turn.
class BehaviourUTurn final : public Behaviour {
public:
    i32 id() const override { return 0x2F; }
    void enter(bool resumed) override;        // 0x100F8410
    i32 update(f32 dt, bool abort) override;  // 0x10104300

    // 0x100FA450: the steering's scale back to 1 (the base's exit, 0x1019F8A0, does nothing)
    i32 stop(i32 reason) override;

private:
    // The game player's look stick, with the input map's checks in front of it: `read` is false
    // when they fail (the original then reads nothing)
    struct LookStick {
        bool read = false;
        f32 x = 0;
    };

    LookStick lookStick() const;

    Gear::Vec3 target_;    // +8: the player's sight turned by pi about its up (the way round)

    // +0x14: the first update's dot product of the sight and the way round, stored and never read
    // (it pairs the sight's x with the target's y; its third factor is an uninitialised local)
    f32 angle_ = 0;        // +0x18: the angle turned so far, signed, up to pi
    f32 direction_ = -1;   // +0x1C: +1 when the pad's last turn was left (+0xC14 > 0), else -1
};

// Behaviour 0x3C (vtable 0x1031ACEC, 8 bytes; prio 0, channels 0x81, blocked 0x80): the stamina's
// refill. The explore state starts it (resumable) every tick it may, which is whenever it isn't
// running and the run isn't (the run blocks channel 0x80); the run's start kills it.
// docs/player.md, Stamina and breathing.
class BehaviourStaminaRefill final : public Behaviour {
public:
    i32 id() const override { return 0x3C; }
    i32 update(f32 dt, bool abort) override;  // 0x101040D0
};

// Player behavior 0x29, vtable 0x1031A764: the airborne fatal-fall fallback.
class BehaviourFatalFall final : public Behaviour {
public:
    i32 id() const override { return 0x29; }
    void enter(bool resumed) override;        // 0x100F79D0
    i32 update(f32 dt, bool abort) override;  // 0x100FF280
    i32 stop(i32 reason) override;            // 0x100F9640

private:
    SoundInstanceList sound_;  // +8: item 24 from sound kit 1
};

}  // namespace Rabbids
