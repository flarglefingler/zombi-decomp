#pragma once

#include "Gear/Math/Math.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Abi/Handles.h"

// PlayerTraversal: the four behaviours with which the player gets over or through something: BehaviourLadder (slot 0x44,
// climbing a ladder), BehaviourObstacle (0x4B, the vault over a low obstacle), BehaviourDeepWater (0x58, the arms in
// deep water: the bag held over the head) and BehaviourCommode (0x4C, pushing a door's commode out of the way).
// Was: behaviour_ladder.h / behaviour_ladder.cpp, behaviour_obstacle.h / behaviour_obstacle.cpp,
// behaviour_deep_water.h / behaviour_deep_water.cpp, behaviour_commode.h / behaviour_commode.cpp.
// Specified by docs/player.md (Behaviours: the ladder 0x44, the obstacle 0x4B, the commode 0x4C),
// docs/gpe/commodes.md and docs/gameplay/water.md 4 (deep water). Each class keeps its own comment below, with
// the addresses.
namespace Rabbids {

class Ladder;
class InteractiveCallback;
class ObstacleLow;
class Puppet;
class DoorBlocker;

// Behaviour 0x44 (vtable 0x1031AC1C, 0x6C bytes, made by 0x100D8610; prio 5, channels 0x13,
// blocked 0x32): climbing a ladder (rabbids::Ladder, the use's case 1). State 0 walks the player
// to the entry (0.5 m out from the callback's point, facing the ladder) and starts the enter
// (310 from the bottom, 321 from the top) with the DYN off; the enter's first half pulls the
// SnapBox1 bone onto the first rung. State 1 climbs: after each step's action the body is snapped
// so that SnapBox1 sits on the nearest rung, and the move stick's forward picks the next action
// up or down from the tables, the exits at the top (rung count − 7) and the bottom (rung 1); at
// the top, looking up peeks over. State 2 waits for the exit's end. The actions' magic boxes move
// the player (the steering's kinematic branch). docs/player.md, Vault and ladders.
class BehaviourLadder final : public Behaviour {
public:
    BehaviourLadder(Ladder* ladder = nullptr, InteractiveCallback* callback = nullptr)
        : ladder_(ladder), callback_(callback) {}
    i32 id() const override { return kBehaviourLadder; }
    void grabHandOff() { raiseAtStop_ = restoreAtStop_ = false; }  // 0x100F6500
    void enter(bool resumed) override;        // 0x100F6D30
    i32 update(f32 dt, bool abort) override;  // 0x100FB490
    void exit(bool aborted) override;         // 0x100F8FA0

private:
    i32 approach(f32 dt);  // state 0
    i32 climb();           // state 1
    i32 leave();           // state 2
    void enterAlign(i32 action);
    void place(const Gear::Mat4& frame);  // the puppet placed by a frame (0x100909D0, puppet vt+0xD8)
    Gear::Mat4 snapBox() const;       // SnapBox1's world matrix (0x10273E90 · the object's)

    i32 state_ = 0;                       // +8: 0 the approach and enter, 1 climbing, 2 the exit
    Ladder* ladder_ = nullptr;            // +0xC
    InteractiveCallback* callback_ = nullptr;  // +0x10: the bottom (+0x30) or the top (+0x2A0)
    Gear::Mat4 snapStart_;                // +0x14: SnapBox1's world matrix as the enter began
    i32 enterFrames_ = 0;                 // +0x54
    bool raiseAtStop_ = true;             // +0x58
    bool restoreAtStop_ = true;           // +0x59: the spheres back and the ladder's collision
    f32 timer_ = 0;                       // +0x5C
    Gear::Vec3 lookStart_;                // +0x60
};

// Behaviour 0x4B (vtable 0x1031AC50, 0x2C bytes, made by 0x100D8650; prio 5, channels 0x13,
// blocked 0x32): the vault over a low obstacle (rabbids::ObstacleLow, the use's case 4). It lowers
// the weapon and walks the player to the stand point 0.5 m before the obstacle's point, turning
// the sight and the look toward it as the weapon goes down; then it asks for the obstacle's
// generic action (JumpOver 0xE8, ClimbOver 0xE9), whose magic box moves the player (the puppet's
// root motion), with the obstacle's own collision and the head sphere off, the yaw input coming
// back after 20 % of the action. docs/player.md, Vault and ladders.
class BehaviourObstacle final : public Behaviour {
public:
    explicit BehaviourObstacle(ObstacleLow* obstacle = nullptr) : obstacle_(obstacle) {}
    i32 id() const override { return kBehaviourObstacle; }
    void enter(bool resumed) override;        // 0x100F6EF0
    i32 update(f32 dt, bool abort) override;  // 0x100FC960
    void exit(bool aborted) override;         // 0x100F9100

private:
    i32 walkIn(f32 dt);   // state 0
    i32 vault(f32 dt);    // state 1

    i32 state_ = 0;                  // +8: 0 the walk-in, 1 the vault
    ObstacleLow* obstacle_ = nullptr;  // +0xC
    Gear::Vec3 lookStart_;           // +0x10
    Gear::Vec3 sightStart_;          // +0x1C
    f32 moveBlend_ = 0;              // +0x28: written, never read
};

// Behaviour 0x58 (vtable 0x1031A730, 0x18 bytes, factory 0x1000E1C0; prio 2, channels 0x11, blocked
// 0x10): the arms in deep water. The actor's update starts it in place of the arms' behaviours
// while its puppet is deeper than 1.2 m (0x100DB340 at 0x100DBCAD); it puts the weapon away, takes
// the backpack out and holds it over the head (the first-person puppet's Backpack_Lift actions,
// 120 to 123, the bag linked to its bone RightProp1) until the water is no deeper than 1.08 m.
// While it runs the puppet is in deep water (+0x28D), which the weapon's, the run's, the
// interactions' and the applications' tests read. docs/gameplay/water.md 4.
class BehaviourDeepWater final : public Behaviour {
public:
    i32 id() const override { return kBehaviourDeepWater; }

    // 0x100F8AF0: the actor's puppet of kind 0 (vt+0xA8(0)) kept (+0x14) and in deep water
    // (0x102722B0); the weapon lowered at 1.5 times (0x100E5A40(1.5)); the bag's reference (+0xC)
    // let go, its link (+0x10) none, the state (+8) 0
    void enter(bool resumed) override;

    // 0x10105900: 0 running, 1 done, 3 aborted
    i32 update(f32 dt, bool abort) override;

    // 0x100FA660: with the puppet, the bag (while its reference holds) hidden, unlinked (0x102722D0)
    // and let go, the puppet out of deep water (0x102722C0); the weapon raised (0x100E5870(1))
    void exit(bool aborted) override;

private:
    i32 state_ = 0;            // +8
    OBJRef* bag_ = nullptr; // +0xC: the bag's reference
    i32 bagLink_ = -1;         // +0x10: its link to the puppet's bone
    Puppet* puppet_ = nullptr; // +0x14
};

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
class BehaviourCommode final : public Behaviour {
public:
    BehaviourCommode(DoorBlocker* lock = nullptr, InteractiveCallback* callback = nullptr)
        : lock_(lock), callback_(callback) {}
    i32 id() const override { return kBehaviourCommode; }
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
    static void followThunk(void* self) { static_cast<BehaviourCommode*>(self)->follow(); }
    OBJ* commode() const;  // 0x100F6570: the lock's m_Blocker when it's a commode

    // The pull's actions by the commode's side and place: the "right" ones (360..362) when it's in
    // place with side 0 or aside with side 1, else the "left" ones (363..365)
    bool right() const;

    i32 state_ = 0;                       // +8: 0 the walk-in and the begin, 1 the loop, 2 the end
    DoorBlocker* lock_ = nullptr;         // +0xC
    InteractiveCallback* callback_ = nullptr;  // +0x10: the lock's callback (the template in use)
    Gear::Mat4 snapStart_;  // +0x14: SnapBox1's world matrix in the begin's first two frames (not read)
    i32 beginFrames_ = 0;  // +0x54
    MDF* kit_ = nullptr;  // +0x58: the commode's sound kit (OBJ_MDFGet class 0x16)
    i64 loopSound_ = 0;  // +0x5C: the loop's sound instance
    bool pullTold_ = false;  // ours (co-op): its door held for the pull (Door::pullSet, coop.md 12.57)
};

}  // namespace Rabbids
