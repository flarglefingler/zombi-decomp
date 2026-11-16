#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Abi/Physics.h"
#include "Rabbids/Reflection/Reflection.h"

// ZombieNavigation.h: how a zombie picks its way. rabbids::CompassRose chooses the locomotion action and its speed
// (the move generic of its speed category: roaming, walking, close range, crawling, ladder, water);
// rabbids::ObstacleAvoidance gives the yaw the steering adds to go round the other actors and the walls ahead.
// Both are members of rabbids::BaseEnemy_Puppet (m_CompassRose +0x4F4, m_ObstacleAvoidance +0x52C), not table
// classes of their own: they have no slot id, only the registrations noted on each class below.
// Was: compass_rose.h, obstacle_avoidance.h (wave 4.2).
// Specified in docs/gameplay/zombies.md 7.4 (the compass rose) and 6.5 (the obstacle avoidance).

namespace Rabbids {

class Puppet;

// rabbids::CompassRose (hash 0x590BC77F, 0x14 bytes, registration 0x1026CE70; a BaseEnemy_Puppet's
// m_CompassRose, +0x4F4): picks a zombie's locomotion action and its speed. While the body has a
// command it asks for the move generic of its speed category (0x20058 roaming, 0x20057 walking,
// 0x2004F close range; 0x20057 crawling, 0x20059 on a ladder, 0x20050 / 0x20051 in water) through
// the body's generic map, and keeps the action's track-list speed (ACT_ItemSpeedGet), which the
// movement step writes into the steering's maximum every frame; the root motion takes the action
// node's magic box. Its registered fields are two debug flags; the tables its reflection data
// carries are fields the DLL no longer registers. docs/gameplay/zombies.md 7.4.
class CompassRose {
public:
    // 0x1026CD30 (from the tree's build, vt+0x114 = 0x100864C0): the puppet (+0xC), its object (+4,
    // a reference), its action kit (+8, the puppet's +0xE4), the speed (+0x10) 0
    void init(Puppet* puppet);

    // 0x1026CD60(dt, command, +0x78A (unread), speed category): with a command, the move generic
    // (0x1026CCD0) played when it isn't the puppet's current one (PlayGenericAction(g, 1, 1, 0),
    // unless ACT_CurIsBlending), and its kit action's item speed kept (+0x10, 0 when the kit lacks
    // the action)
    void update(bool command, i32 speedCategory);

    // 0x1026CCC0
    f32 speed() const { return speed_; }

    // 0x1026CC10: the custom flags a command adds (the body's vt+0x118): 0x16000 (the magic box's
    // direction and speed, and bit 0x10000), none on a ladder
    u32 customFlags() const;

    // 0x1026CC30: the root action node's magic-box move (ACT_NodeMBMoveGet) in the world's axes
    // (OBJ_VecLocalToGlobal)
    Gear::Vec3 mbMove() const;

    // 0x1026CCD0(speed category, category, -, in water)
    static i32 genericFor(i32 speedCategory, i32 category, bool inWater);

private:
    Puppet* puppet_ = nullptr;  // +0xC
    OBJ* object_ = nullptr;     // +4
    MDF* kit_ = nullptr;        // +8
    f32 speed_ = 0;             // +0x10
};

// rabbids::ObstacleAvoidance (registration 0x1026FF60; a BaseEnemy_Puppet's m_ObstacleAvoidance,
// +0x52C): the yaw a zombie's steering adds to its wobble to go round the other actors and the walls
// ahead. Each frame (0x1026FAE0) every rabbids::Actor the enemy manager has registered alive within
// the range (but its own), and the hits of two rays cast along the sight from 0.5 m above the feet,
// m_StaticGeometryRaycastOffset to each side (read a frame late: the rays are queued in an
// asynchronous context), each add, when in front (|a| < π/2, a the angle from the sight, positive
// to the left), m_CoeffByDistanceCurve(distance) × clamp(1 − k·sign(a), 0.2, 1) × (π/2 − |a|) ×
// sign(a) and its weight; the result is the weighted mean (over at least 1). A positive yaw turns
// the target clockwise (MTH_VecRotate), to the right: away from an obstacle on the left. Without a
// curve nothing is added. docs/gameplay/zombies.md 6.5.
class ObstacleAvoidance {
public:
    ~ObstacleAvoidance();

    // The reflected fields: m_DistanceMax (+0), m_CoeffByDistanceCurve (+4),
    // m_ImmediateObstacleDistanceMax (+0xC), m_StaticGeometryRaycastOffset (+0x10)
    void load(const reflx::View& view);

    // 0x1026FE80: the puppet (+0x18), then the reset
    void init(Puppet* puppet);

    // 0x1026FEA0: the flags and sums cleared, the pending ray results released, the rays and their
    // params reset
    void reset();

    // 0x1026FAE0(dt, the distance to the target, k: the target's +0x48): the yaw (rad)
    f32 compute(f32 distanceToTarget, f32 sideBias);

    bool bothRaysHit() const { return bothRaysHit_; }  // +0x1C (the last frame's results)
    bool actorNear() const { return actorNear_; }      // +0x1D: an obstacle nearer than the immediate distance

private:
    // 0x1026F870: a point's contribution (its angle and distance in the puppet's frame)
    void contrib(Gear::Vec3 point, f32 immediateDistance, bool* nearFlag);

    f32 m_DistanceMax = 0;                        // +0 m_DistanceMax
    MathCurve* m_CoeffByDistanceCurve = nullptr;  // +4 m_CoeffByDistanceCurve
    f32 m_ImmediateObstacleDistanceMax = 0;       // +0xC m_ImmediateObstacleDistanceMax
    f32 m_StaticGeometryRaycastOffset = 0;        // +0x10 m_StaticGeometryRaycastOffset
    Puppet* puppet_ = nullptr;                    // +0x18
    bool bothRaysHit_ = false;                    // +0x1C
    bool actorNear_ = false;                      // +0x1D
    f32 weights_ = 0;                             // +0x20: the sum of the contributions' weights
    f32 angles_ = 0;                              // +0x24: the sum of the contributions' weighted yaws
    f32 k_ = 0;                                   // +0x28: the target's +0x48, the side bias of a contribution
    Gear::Vec3 pos_, sight_, right_;              // +0x2C, +0x38, +0x44
    Gear::Mat4 matrix_;                           // +0x50

    // The two rays (+0x88..: shape, params, pending result), left and right
    struct Ray {
        physics::Ray* ray = nullptr;
        physics::QueryParams* params = nullptr;
        physics::Result* result = nullptr;
    } rays_[2];
};

}  // namespace Rabbids
