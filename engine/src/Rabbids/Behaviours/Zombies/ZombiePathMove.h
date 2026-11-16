#pragma once

#include <array>
#include <vector>

#include "Abi/Navigation.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Entity/EntityCommand.h"

// ZombiePathMove (header; the class is built from ZombiePathMove.cpp and ZombiePathMoveLinks.cpp):
// BehaviourPathMove, the zombies' path follower (slot 0x11, kBehaviourPathMove; with its own update the chase 0x1D,
// Rabbids/Behaviours/Zombies/ZombiePursuit.h, derives from it). The path and the steps along it are in
// ZombiePathMove.cpp; the navigation links (a link's claim, its crossing, the door's bash) are in
// ZombiePathMoveLinks.cpp: one class, two sources, kept apart to stay under the file cap.
// Was: behaviour_path_move.h / behaviour_path_move.cpp (the header already had this name) and
// behaviour_path_move_links.cpp.
// Specified by: docs/gameplay/zombies.md 6.2, 6.3; docs/known-bugs.md #42; docs/deviations.md T72.
//
// The zombies' path move (constructor 0x100A68F0, 0x300 bytes, vtable 0x10326280; ours: the class's
// name isn't known): behaviour 0x11 of their table (the brain's go-to-point and back-off) and, with
// its own update, the chase 0x1D (Rabbids/Behaviours/Zombies/ZombiePursuit.h). It asks navigation::Interface for a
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
namespace Rabbids {

class Actor;
class BaseEnemy_Puppet;
class Crossable_Gen;
class Door;
class EnemyManager;

class BehaviourPathMove : public Behaviour {
public:
    explicit BehaviourPathMove(i32 id = kBehaviourPathMove) : id_(id) {}
    ~BehaviourPathMove() override;
    i32 id() const override { return id_; }

    // 0x100A7E00: the command (0x10259F00, 0x10259C50), the speed category (+0x198) and run (+0x19C)
    void configure(const EntityCommand& command, i32 speedCategory, bool run);

    // 0x100A77E0: the puppet's speed category and the steering's run (+0x20E), its action dropped
    // (vt+0x128(−1, 1)); the outcome 0; the path asked for (0x100A6E50)
    void enter(bool resumed) override;

    // 0x100A7970
    i32 update(f32 dt, bool abort) override;

    // 0x100A78A0: the crossing lock off, the puppet's +0x1F0 0, the path released, the action
    // stopped, a climbing puppet back to category 2
    void exit(bool aborted) override;

    // The navigation link types (a link info's type; the actor's vt+0xF8 asks its actions by it).
    // [V] the numbers are the DLL's; the names of the climbs are by use ([I])
    static constexpr u32 kLinkTypeWalk = 0x01;     // the default type: walked on
    static constexpr u32 kLinkTypeClimb02 = 0x02;  // [I] a climb (its actions from 0x10097020)
    static constexpr u32 kLinkTypeClimb04 = 0x04;  // [I] a climb
    static constexpr u32 kLinkTypeClimb08 = 0x08;  // [I] a climb
    static constexpr u32 kLinkTypeLadderA = 0x10;  // a ladder-like link (kit action 0x1EA), crossed as a NET
    static constexpr u32 kLinkTypeLadderB = 0x20;  // a ladder-like link (kit action 0x1EB), crossed as a NET
    static constexpr u32 kLinkTypeClimb40 = 0x40;  // [I] a climb
    static constexpr u32 kLinkTypeClimb80 = 0x80;  // [I] a climb
    static constexpr u32 kLinkTypeDoor = 0x200;    // a door (DOOR_LOOP_1, _2, _END); walked on while open

    // The puppet's categories (vt+0x120 sets one, vt+0x124 gives the default)
    static constexpr i32 kCategoryClimbing = 3;  // while it crosses a link by climbing
    static constexpr i32 kCategoryGround = 2;    // [I] what a climbing puppet goes back to (0x100A78A0)

    // A direction component this small counts as zero (the DLL's immediate)
    static constexpr f32 kEpsilon = 0.0001f;

    // Tools
    i32 outcome() const { return outcome_; }
    i32 crossingState() const { return crossingState_; }
    Gear::Vec3 waypoint() const { return waypoint_; }
    bool complete() const { return complete_; }

protected:
    // The crossing state (+0x2E8): what the follower does besides walking the path
    enum CrossingState : i32 {
        kCrossingFollow = 0,         // walking the path
        kCrossingEnterCategory = 1,  // an action toward the puppet's default category, played first
        kCrossingTurn = 2,           // the turn on the spot
        kCrossingLinkActions = 3,    // a link's actions (a climb's up, fall and landing)
        kCrossingNet = 4,            // a NET's crossing (the shipped two-node ladders and walls)
        kCrossingDoorBash = 5,       // a closed door's bash
    };

    // A link type has 3 steps (0 to 2: the actor's vt+0xF8 asks them by number)
    static constexpr u32 kLinkStepCount = 3;

    // A door's steps (+0x2F8): it holds; its first part gave way (DOOR_LOOP_2); it gave way (DOOR_LOOP_END)
    static constexpr i32 kDoorStepHolding = 0;
    static constexpr i32 kDoorStepBreaking = 1;
    static constexpr i32 kDoorStepGaveWay = 2;

    // A NET's steps (+0x2F8): the entry to the first node and the exit from the last, up or down by the nodes' heights
    static constexpr i32 kNetStepEnterUp = 1;
    static constexpr i32 kNetStepEnterDown = 2;
    static constexpr i32 kNetStepExitUp = 3;
    static constexpr i32 kNetStepExitDown = 4;

    Actor& actor() const;
    BaseEnemy_Puppet* puppet() const;
    void request();           // 0x100A6E50
    void fetch();             // 0x100A76B0
    void advance();           // 0x100A7E40
    void turnStart();         // 0x100A8820
    void turnUpdate(f32 dt);  // 0x100A8A60

    void command();  // 0x100A8BA0

    // The steps of command(), in its order
    void commandStraightAtEntity(const Gear::Vec3& pos, const Gear::Vec3& sight);  // no more points: at the entity
    void commandRefreshWaypoints(const Gear::Vec3& pos);  // the points again, the waypoints from them
    void commandNetOffset(const Gear::Vec3& pos);         // a NET action's MagicBox offset on the waypoint
    void commandGoToWaypoint();                           // the go-to with its radius and arrival speed
    void commandSight(const Gear::Vec3& pos, const Gear::Vec3& sight);  // the sight halfway between the segments
    void commandSide(const Gear::Vec3& pos);  // the side of the way the actor is on (+0xC4)

    void follow(f32 dt, bool playing, f32* blend);  // 0x100A9B60

    // The steps of follow(), in its order
    bool followArrival();         // the action over: the NET's exit, the arrival; true: follow is done
    void followPartialPathEnd();  // a partial path's end: failed, or the last stretch straight
    void followClimbing();        // a climbing puppet: failed when its ladder link is off
    bool followStuck(f32 dt);     // the stuck timer; true: aborted
    void followRecompute(f32 dt, f32 distance, f32 moved);  // the path asked for again after 1 s off target
    void followBlendToTarget(const Gear::Vec3& target, f32 distance, EnemyManager* enemyManager, f32* blend);
    void followBlendToWaypoint(const Gear::Vec3& puppetPos, EnemyManager* enemyManager, f32* blend);

    // The links (ZombiePathMoveLinks.cpp)
    bool claim();                // 0x100A8720
    void release();              // 0x100A7D10
    bool linkPlay();             // 0x100A7C70
    void linkUpdate(f32 dt);     // 0x100A9860
    void doorBash(f32 dt);       // 0x100A9900
    Gear::Vec3 linkDir() const;  // 0x100A75A0
    void linkStart();            // 0x100A7E40's start of a link at the current point
    void linkSkipOpen();         // 0x100A7E40's walk-on links
    void netAdvance();           // 0x100A7E40's NET crossing state 4

    i32 id_;
    EntityCommand command_;                                        // +8: the command it was given
    EntityCommand submittedCommand_;                               // +0xD0: the command it submits each frame
    i32 speedCategory_ = 0;                                        // +0x198
    bool run_ = false;                                             // +0x19C
    navigation::PathRequest pathRequest_;                          // +0x1A0
    std::array<navigation::PathFilterEntry, 2> linkCostFilter_{};  // +0x1F0
    navigation::Path* path_ = nullptr;                             // +0x1FC
    navigation::PathPoint currentPoint_;                           // +0x200
    navigation::PathPoint nextPoint_;                              // +0x238
    Gear::Vec3 previousWaypoint_, waypoint_, nextWaypoint_;        // +0x270, +0x27C, +0x288
    bool previousIsLink_ = false;                                  // +0x294
    bool currentIsLink_ = false;                                   // +0x295
    f32 recomputeTimer_ = 0;                                       // +0x2B4
    f32 stuckTimer_ = 0;                                           // +0x2B8
    bool atLinkStart_ = false;                                     // +0x2BC
    bool hasNextPoint_ = false;                                    // +0x2BD
    bool complete_ = false;                                        // +0x2BE
    bool morePoints_ = false;                                      // +0x2BF
    i32 outcome_ = kRunning;                                       // +0x2D4
    f32 turnTotal_ = 0;                                            // +0x2D8
    f32 turnLeft_ = 0;                                             // +0x2DC
    f32 turnBlend_ = 1;                                            // +0x2E0
    f32 turnScale_ = 0;                                            // +0x2E4
    OBJ* linkObject_ = nullptr;                                    // +0x2A8: the claimed link's object
    Crossable_Gen* link_ = nullptr;                                // +0x2AC
    Door* door_ = nullptr;                                         // +0x2B0: its object's door
    i32 crossingState_ = kCrossingFollow;                          // +0x2E8

    // The NET entry/exit action (distinct from +0x2F4)
    i32 netAction_ = -1;                                           // +0x2EC
    i32 linkType_ = -1;                                            // +0x2F0
    i32 action_ = -1;                                              // +0x2F4

    // The link's step (the actor's vt+0xF8's sub)
    i32 linkStep_ = 0;                                             // +0x2F8
    std::vector<OBJ*> netNodes_;                                   // +0x2C0: the NET crossing's node objects

    // The planar link direction before the host path advances past the link
    Gear::Vec3 netDirection_;
    OBJ* netCurrent_ = nullptr;                                    // +0x298
    OBJ* netNext_ = nullptr;                                       // +0x2A0
};

}  // namespace Rabbids
