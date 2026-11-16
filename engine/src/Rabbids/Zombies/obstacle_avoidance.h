#pragma once

#include "Abi/Handles.h"
#include "Abi/Physics.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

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
namespace rabbids {

class Puppet;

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
    f32 compute(f32 distance, f32 k);
    bool bothRaysHit() const { return bothRaysHit_; }  // +0x1C (the last frame's results)
    bool actorNear() const { return actorNear_; }      // +0x1D: an obstacle nearer than the immediate distance

private:
    // 0x1026F870: a point's contribution (its angle and distance in the puppet's frame)
    void contrib(core::Vec3 p, f32 near, bool* flag);

    f32 m_DistanceMax = 0;                 // +0 m_DistanceMax
    MathCurve* m_CoeffByDistanceCurve = nullptr;    // +4 m_CoeffByDistanceCurve
    f32 m_ImmediateObstacleDistanceMax = 0;                   // +0xC m_ImmediateObstacleDistanceMax
    f32 m_StaticGeometryRaycastOffset = 0;                   // +0x10 m_StaticGeometryRaycastOffset
    Puppet* puppet_ = nullptr;            // +0x18
    bool bothRaysHit_ = false;            // +0x1C
    bool actorNear_ = false;              // +0x1D
    f32 weights_ = 0;                     // +0x20
    f32 angles_ = 0;                      // +0x24
    f32 k_ = 0;                           // +0x28
    core::Vec3 pos_, sight_, right_;      // +0x2C, +0x38, +0x44
    core::Mat4 matrix_;                   // +0x50

    // The two rays (+0x88..: shape, params, pending result), left and right
    struct Ray {
        physics::Ray* ray = nullptr;
        physics::QueryParams* params = nullptr;
        physics::Result* result = nullptr;
    } rays_[2];
};

}  // namespace rabbids
