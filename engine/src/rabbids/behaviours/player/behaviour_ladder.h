#pragma once

#include "gear/math.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x44 (vtable 0x1031AC1C, 0x6C bytes, made by 0x100D8610; prio 5, channels 0x13,
// blocked 0x32): climbing a ladder (rabbids::Ladder, the use's case 1). State 0 walks the player
// to the entry (0.5 m out from the callback's point, facing the ladder) and starts the enter
// (310 from the bottom, 321 from the top) with the DYN off; the enter's first half pulls the
// SnapBox1 bone onto the first rung. State 1 climbs: after each step's action the body is snapped
// so that SnapBox1 sits on the nearest rung, and the move stick's forward picks the next action
// up or down from the tables, the exits at the top (rung count − 7) and the bottom (rung 1); at
// the top, looking up peeks over. State 2 waits for the exit's end. The actions' magic boxes move
// the player (the steering's kinematic branch). docs/player.md, Vault and ladders.
namespace rabbids {

class Ladder;
class InteractiveCallback;

class zd_BehaviourLadder final : public zd_Behaviour {
public:
    zd_BehaviourLadder(Ladder* ladder = nullptr, InteractiveCallback* callback = nullptr)
        : ladder_(ladder), callback_(callback) {}
    i32 id() const override { return 0x44; }
    void grabHandOff() { raiseAtStop_ = restoreAtStop_ = false; }  // 0x100F6500
    void enter(bool resumed) override;        // 0x100F6D30
    i32 update(f32 dt, bool abort) override;  // 0x100FB490
    void exit(bool aborted) override;         // 0x100F8FA0

private:
    i32 approach(f32 dt);  // state 0
    i32 climb();           // state 1
    i32 leave();           // state 2
    void enterAlign(i32 action);
    void place(const core::Mat4& m);  // the puppet placed by a frame (0x100909D0, puppet vt+0xD8)
    core::Mat4 snapBox() const;       // SnapBox1's world matrix (0x10273E90 · the object's)

    i32 state_ = 0;                       // +8: 0 the approach and enter, 1 climbing, 2 the exit
    Ladder* ladder_ = nullptr;            // +0xC
    InteractiveCallback* callback_ = nullptr;  // +0x10: the bottom (+0x30) or the top (+0x2A0)
    core::Mat4 snapStart_;                // +0x14: SnapBox1's world matrix as the enter began
    i32 enterFrames_ = 0;                 // +0x54
    bool raiseAtStop_ = true;             // +0x58
    bool restoreAtStop_ = true;           // +0x59: the spheres back and the ladder's collision
    f32 timer_ = 0;                       // +0x5C
    core::Vec3 lookStart_;                // +0x60
};

}  // namespace rabbids
