#pragma once

#include <array>
#include <vector>

#include "abi/navigation.h"
#include "rabbids/behaviours/behaviour.h"
#include "rabbids/entity/entity_command.h"

// The zombies' path move (constructor 0x100A68F0, 0x300 bytes, vtable 0x10326280; zd_: the class's
// name isn't known): behaviour 0x11 of their table (the brain's go-to-point and back-off) and, with
// its own update, the chase 0x1D (rabbids/behaviours/bunny/behaviour_chase.h). It asks navigation::Interface for a
// path to its command's target (a point, or an entity: then its position) and follows it waypoint
// by waypoint, each frame submitting a command to the current one with the sight halfway between
// the two segments' directions; from a standstill it first turns on the spot (the generic turn
// actions, 0x6000000 + the side); it recomputes the path once the target has moved off its
// arrival radius for 1 s, and gives up stuck. Its fields: +8 the command it was given, +0xD0 the
// command it submits, +0x198 the speed category, +0x19C run, +0x1A0 the path request, +0x1FC the
// path, +0x200 / +0x238 the current and next points, +0x270 / +0x27C / +0x288 the previous,
// current and next waypoints, +0x2B4 / +0x2B8 the recompute and stuck timers, +0x2BD a point,
// +0x2BE the path complete, +0x2BF more points, +0x2D4 the outcome (0 running, 1 done, 2 failed,
// 3 aborted), +0x2D8.. the turn, +0x2E8 the crossing state (0 follow, 1 an action toward the
// puppet's default category, 2 the turn, 3 a link's actions, 5 a door's bash), +0x2F4 the action
// it plays. A link on the path (a point that starts one, its rabbids::Crossable_Gen by client id)
// is claimed and crossed by its type's steps (the actor's vt+0xF8) or, a closed door, bashed.
// A link's NET uses +0x2C0's nodes, +0x298 / +0x2A0 and crossing state 4 for the
// shipped two-node ladders. docs/gameplay/zombies.md 6.2, 6.3; deviations T72.
namespace rabbids {

class Actor;
class BaseEnemy_Puppet;
class Crossable_Gen;
class Door;

class zd_BehaviourPathMove : public zd_Behaviour {
public:
    explicit zd_BehaviourPathMove(i32 id = 0x11) : id_(id) {}
    ~zd_BehaviourPathMove() override;
    i32 id() const override { return id_; }

    // 0x100A7E00: the command (0x10259F00, 0x10259C50), the speed category (+0x198) and run (+0x19C)
    void configure(const zd_EntityCommand& command, i32 speedCategory, bool run);

    // 0x100A77E0: the puppet's speed category and the steering's run (+0x20E), its action dropped
    // (vt+0x128(−1, 1)); the outcome 0; the path asked for (0x100A6E50)
    void enter(bool resumed) override;
    // 0x100A7970
    i32 update(f32 dt, bool abort) override;
    // 0x100A78A0: the crossing lock off, the puppet's +0x1F0 0, the path released, the action
    // stopped, a climbing puppet back to category 2
    void exit(bool aborted) override;

    // Tools
    i32 outcome() const { return state_; }
    i32 crossingState() const { return crossing_; }
    core::Vec3 waypoint() const { return w_; }
    bool complete() const { return complete_; }

protected:
    Actor& actor() const;
    BaseEnemy_Puppet* puppet() const;
    void request();                                 // 0x100A6E50
    void fetch();                                   // 0x100A76B0
    void advance();                                 // 0x100A7E40
    void turnStart();                               // 0x100A8820
    void turnUpdate(f32 dt);                        // 0x100A8A60
    void command();                                 // 0x100A8BA0
    void follow(f32 dt, bool playing, f32* blend);  // 0x100A9B60
    // The links (behaviour_path_move_links.cpp)
    bool claim();                    // 0x100A8720
    void release();                  // 0x100A7D10
    bool linkPlay();                 // 0x100A7C70
    void linkUpdate(f32 dt);         // 0x100A9860
    void doorBash(f32 dt);           // 0x100A9900
    core::Vec3 linkDir() const;      // 0x100A75A0
    void linkStart();                // 0x100A7E40's start of a link at the current point
    void linkSkipOpen();             // 0x100A7E40's walk-on links
    void netAdvance();               // 0x100A7E40's NET crossing state 4

    i32 id_;
    zd_EntityCommand command_;  // +8
    zd_EntityCommand work_;     // +0xD0
    i32 speedCategory_ = 0;     // +0x198
    bool run_ = false;          // +0x19C
    navigation::zd_PathRequest request_;  // +0x1A0
    std::array<navigation::zd_PathFilterEntry, 2> filter_{};  // +0x1F0
    navigation::zd_Path* path_ = nullptr;  // +0x1FC
    navigation::zd_PathPoint cur_;   // +0x200
    navigation::zd_PathPoint next_;  // +0x238
    core::Vec3 p0_, w_, n_;          // +0x270, +0x27C, +0x288
    bool prevLink_ = false;          // +0x294
    bool curLink_ = false;           // +0x295
    f32 recompute_ = 0;              // +0x2B4
    f32 stuck_ = 0;                  // +0x2B8
    bool atLink_ = false;            // +0x2BC
    bool hasPoint_ = false;          // +0x2BD
    bool complete_ = false;          // +0x2BE
    bool more_ = false;              // +0x2BF
    i32 state_ = 0;                  // +0x2D4
    f32 turnTotal_ = 0;              // +0x2D8
    f32 turnLeft_ = 0;               // +0x2DC
    f32 turnBlend_ = 1;              // +0x2E0
    f32 turnScale_ = 0;              // +0x2E4
    zd_OBJ* linkObject_ = nullptr;   // +0x2A8: the claimed link's object
    Crossable_Gen* link_ = nullptr;  // +0x2AC
    Door* door_ = nullptr;           // +0x2B0: its object's door
    i32 crossing_ = 0;               // +0x2E8
    i32 netAction_ = -1;              // +0x2EC: NET entry/exit action, distinct from +0x2F4
    i32 linkType_ = -1;              // +0x2F0
    i32 action_ = -1;                // +0x2F4
    i32 linkStep_ = 0;               // +0x2F8: the link's step (the actor's vt+0xF8's sub)
    std::vector<zd_OBJ*> netNodes_;  // +0x2C0: the NET crossing's node objects
    core::Vec3 netDirection_;        // planar link direction before the host path advances past the link
    i32 netPhase_ = 0;               // 0 enter, 1 traverse, 2 exit, 3 done for a two-node ladder
    zd_OBJ* netCurrent_ = nullptr;   // +0x298
    zd_OBJ* netNext_ = nullptr;      // +0x2A0
};

}  // namespace rabbids
