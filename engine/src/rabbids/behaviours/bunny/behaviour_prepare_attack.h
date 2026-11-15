#pragma once

#include "rabbids/behaviours/bunny/behaviour_path_move.h"

// Behaviours 0x4D and 0x3B of the zombies' table, the prepare punch and the prepare grab (one class,
// constructor 0x100AA910, 0x340 bytes, on the path move 0x100A68F0: vtables 0x10324680 and
// 0x10326310; prio 3, channels 0x13, blocked 0x12): the lunge's generic action played at the rate
// that makes it last the dodge's window, the zombie facing its target and turning at
// m_PrepareGrab_RotationSpeedCoeffCurve's rate; at the window's end the dodge is decided by its
// type (the distance, the angle, the push) and the target's line of sight and slots: connected (1)
// or avoided (2). The grab's avoided case plays the miss and sets the cool-down before it ends.
// docs/gameplay/zombies.md 4.4.
namespace rabbids {

class Entity;
class PlayableActor;

class zd_BehaviourPrepareAttack final : public zd_BehaviourPathMove {
public:
    explicit zd_BehaviourPrepareAttack(i32 id) : zd_BehaviourPathMove(id) {}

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
    bool inAngle(core::Vec3 zombie, core::Vec3 target) const;

    // vt+0x38 at the decision: the punch's nothing (0x10272340); the grab's 0x100AAC50 (avoided: the
    // miss, 0x2000007 for the variant 1 else 0x2000002, and a rage step)
    void decided(PlayableActor* target);

    // vt+0x3C once decided and the window over: the punch's 0x100AAD70 (the result); the grab's
    // 0x100AAD00 (connected: 1; avoided: the result once the miss ended, and the cool-down)
    void finish(i32* ret);

    zd_OBJRef* target_ = nullptr;  // +0x300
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

}  // namespace rabbids
