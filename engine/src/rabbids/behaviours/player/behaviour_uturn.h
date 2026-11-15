#pragma once

#include "gear/math.h"
#include "rabbids/behaviours/behaviour.h"

// The U-turn, behaviour 0x2F (vtable 0x1031A660, made by 0x1000E160, 0x20 bytes; prio 4, channels
// 3, blocked 2): the V key (action 32), or a run with the stick pulled back past the run-strafe
// curve's -0.3, turns the player half a circle about the vertical in the direction of the pad's
// last turn (to the right without one, which the keyboard and mouse always give), at the
// angular speed m_UturnCurveAngularSpeed (Uturn.crv) has for the angle turned so far. The move
// input may carry the body forward once it is within about 75 degrees of the way round. It ends
// when the turn reaches pi; a pad's look stick pushed sideways lets the last step carry on past
// it. docs/player.md, The U-turn.
namespace rabbids {

class zd_BehaviourUTurn final : public zd_Behaviour {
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

    core::Vec3 target_;    // +8: the player's sight turned by pi about its up (the way round)

    // +0x14: the first update's dot product of the sight and the way round, stored and never read
    // (it pairs the sight's x with the target's y; its third factor is an uninitialised local)
    f32 angle_ = 0;        // +0x18: the angle turned so far, signed, up to pi
    f32 direction_ = -1;   // +0x1C: +1 when the pad's last turn was left (+0xC14 > 0), else -1
};

}  // namespace rabbids
