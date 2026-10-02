#pragma once

#include "core/math.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x49 (vtable 0x1031A6FC, 0x1C bytes, made by 0x100D88D0; prio 5, channels 0x13,
// blocked 0x32): the slide under (rabbids::SlideArea, the use's case 3). It lowers the weapon and
// walks the player to 1 m before the area's point, facing through it, the view pitching toward
// 6 m beyond the area as the weapon goes down; then it asks for the generic action 0x100000A (349
// Interaction_SlideUnder), whose magic box moves the player (the puppet's root motion: direction,
// speed and turn, gravity on) with the head sphere off, the view levelling back to the body's at
// π/2 rad/s. docs/player.md, Slide under.
namespace rabbids {

class SlideArea;

class zd_BehaviourSlide final : public zd_Behaviour {
public:
    explicit zd_BehaviourSlide(SlideArea* area = nullptr) : area_(area) {}
    i32 id() const override { return 0x49; }
    void enter(bool resumed) override;        // 0x100F8230
    i32 update(f32 dt, bool abort) override;  // 0x10103170
    void exit(bool aborted) override;         // 0x100FA2F0

private:
    i32 walkIn();          // state 0
    i32 slide(f32 dt);     // state 1

    i32 state_ = 0;              // +8: 0 the walk-in, 1 the slide
    SlideArea* area_ = nullptr;  // +0xC
    core::Vec3 lookStart_;       // +0x10: the look when it started
};

}  // namespace rabbids
