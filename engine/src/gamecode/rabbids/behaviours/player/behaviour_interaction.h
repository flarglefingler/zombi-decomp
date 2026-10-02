#pragma once

#include "core/math.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x34 (vtable 0x1031AB78, 0x60 bytes, made by 0x100D8980; prio 5, channels 0x13,
// blocked 0x32): the interaction a template's use starts (0x100E0190, the default case: the crouch
// areas' type 2). Its first update uses the template (a crouch area marks the actor in it) and asks
// for the template's generic action; it ends when that action has played (at once for none). The
// walk-in (a template's vt+0xA0: 1.5 s toward its point), the third-person view and the world
// modifier toggle aren't the crouch area's and aren't mirrored. docs/player.md, Interactions.
namespace rabbids {

class InteractiveTemplate;

class zd_BehaviourInteraction : public zd_Behaviour {
public:
    explicit zd_BehaviourInteraction(InteractiveTemplate* t = nullptr) : template_(t) {}
    i32 id() const override { return 0x34; }
    // 0x100E27C0: the template (+0x10) and its object's reference (+0xC)
    void templateSet(InteractiveTemplate* t) { template_ = t; }
    void enter(bool resumed) override;        // 0x100F8520
    i32 update(f32 dt, bool abort) override;  // 0x101049C0
    void exit(bool aborted) override;         // 0x100FA480

private:
    void viewMode(bool on);  // 0x100F6450

    i32 state_ = 0;                          // +8: 0 the walk-in, 1 the action, 2 done
    InteractiveTemplate* template_ = nullptr;  // +0x10 (+0xC its object)
    i32 generic_ = -1;                       // +0x14: the generic action asked for
    bool viewMode_ = false;                  // +0x18: the view mode 2 set (signal list 1009)
    f32 timer_ = 0;                          // +0x1C: the walk-in's time left
    core::Mat4 start_;                       // +0x20: the puppet's matrix at the start
};

// Behaviour 0x35 (vtable 0x1031ABAC, made by 0x100D89E0; prio 5, channels 0x01, blocked 0x00): the
// same enter, update and exit as 0x34, for a template whose use ends the interaction (vt+0xE8: a
// door's callback). It blocks none of the walk's channels, so the controller keeps exploring.
// docs/gpe/doors.md 7.2.
class zd_BehaviourInteraction35 final : public zd_BehaviourInteraction {
public:
    explicit zd_BehaviourInteraction35(InteractiveTemplate* t = nullptr) : zd_BehaviourInteraction(t) {}
    i32 id() const override { return 0x35; }
};

}  // namespace rabbids
