#pragma once

#include "abi/handles.h"
#include "core/math.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x4C (vtable 0x1031AD20, 0x60 bytes, made by 0x100D8890 -> constructor 0x1000CE00;
// prio 5, channels 0x13, blocked 0x12): the push of a door's commode (a rabbids::DoorBlocker of
// type 5, the use's case 5 with the door's first commode, 0x100DF3C0). State 0 walks the player to
// 0.8 m before the commode and, once there with the weapon down, plays the pull's begin (360
// Interaction_Pull_Right_Begin or 363 _Left_, by the commode's side and whether it's in place); from
// the begin's third frame the body is placed every frame so that its SnapBox1 bone sits on the
// commode. State 1 plays the loop (361 / 364, root motion) again and again, the commode following
// SnapBox1 through the puppet's update delegate (0x10106CB0), until the player passes the commode's
// destination (aside, or the door's interaction point), then the end (362 / 365). State 2 waits for
// it and marks the lock used, which switches it once the use is over. docs/gpe/commodes.md.
namespace rabbids {

class DoorBlocker;
class InteractiveCallback;

class zd_BehaviourCommode final : public zd_Behaviour {
public:
    zd_BehaviourCommode(DoorBlocker* lock = nullptr, InteractiveCallback* callback = nullptr) : lock_(lock), callback_(callback) {}
    i32 id() const override { return 0x4C; }
    void enter(bool resumed) override;        // 0x100F7E80
    i32 update(f32 dt, bool abort) override;  // 0x10101A60
    void exit(bool aborted) override;         // 0x100F9E30

private:
    i32 approach(f32 dt);  // state 0: the walk-in and the begin
    void begin();          // state 0 while the begin plays: the body placed on the commode
    i32 pull();            // state 1
    i32 leave();           // state 2
    // 0x10106CB0, the puppet's update delegate while the loop plays: the commode at SnapBox1
    void follow();
    static void followThunk(void* self) { static_cast<zd_BehaviourCommode*>(self)->follow(); }
    zd_OBJ* commode() const;  // 0x100F6570: the lock's m_Blocker when it's a commode
    // The pull's actions by the commode's side and place: the "right" ones (360..362) when it's in
    // place with side 0 or aside with side 1, else the "left" ones (363..365)
    bool right() const;

    i32 state_ = 0;                       // +8: 0 the walk-in and the begin, 1 the loop, 2 the end
    DoorBlocker* lock_ = nullptr;         // +0xC
    InteractiveCallback* callback_ = nullptr;  // +0x10: the lock's callback (the template in use)
    core::Mat4 snapStart_;                // +0x14: SnapBox1's world matrix in the begin's first two frames (not read)
    i32 beginFrames_ = 0;                 // +0x54
    zd_MDF* kit_ = nullptr;               // +0x58: the commode's sound kit (OBJ_MDFGet class 0x16)
    i64 loopSound_ = 0;                   // +0x5C: the loop's sound instance
};

}  // namespace rabbids
