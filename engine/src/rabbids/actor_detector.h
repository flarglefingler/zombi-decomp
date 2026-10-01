#pragma once

#include "rabbids/actor.h"

// rabbids::ActorDetector (hash 0xB2130377, size 0x468, registration 0x102594A0, constructor
// 0x102579E0, vtable 0x10345F80; base rabbids::Actor): an actor that perceives, the zombie's base
// (rabbids::BunnyActor). Its fields: the detector's type, distance, height and half-angle, the
// memory, the torch's radius, the reactions' durations and the perception capacity; its update
// (vt+0x204, 0x10258C60) is docs/gameplay/zombies.md 5.2 and isn't mirrored yet (the perception's
// run). The reset (0x10259420) keeps the type, the distance, the capacity and the memory at +0x3D0
// .. +0x3DC, which the omniscience switch (vt+0x150, 0x10257E80) restores. docs/gameplay/zombies.md
// 5.1.
namespace rabbids {

class ActorDetector : public Actor {
public:
    ActorDetector(const reflx::View& values, const char* className);

    i32 detectorType() const { return detectorType_; }        // +0x378 m_DetectorType
    f32 detectionDistance() const { return detectionDistance_; }  // +0x37C m_detectionDistance
    f32 detectionHeight() const { return detectionHeight_; }  // +0x380 m_detectionHeight
    f32 sightAngle() const { return sightAngle_; }            // +0x38C m_SightAngle (degrees, a half angle)
    f32 targetLifeTime() const { return targetLifeTime_; }    // +0x390 m_targetLifeTime
    u32 perceptionCapacity() const { return capacity_; }      // +0x3D8: the capacity the detector uses

    // 0x10258BC0 (capacity, `keep`): the capacity the detector uses (+0x3D8). [I] Its other work
    // (the stimuli's habituation with `keep`) waits for the perception.
    void capacitySet(u32 capacity, bool keep) {
        (void)keep;
        capacity_ = capacity;
    }
    // vt+0x150 (0x10257E80): the omniscience mode (1 every live player detected, 2 blind and deaf,
    // else the saved type and capacity) for a duration (−1: for good). [I] Only kept here: the
    // detector isn't mirrored yet.
    void omniscientSet(i32 mode, f32 duration) {
        omniscient_ = mode;
        omniscientTime_ = duration;
    }
    i32 omniscient() const { return omniscient_; }

protected:
    // The reset's part (0x10259420, after the Actor's 0x10256AC0): +0x3D0 = m_DetectorType, +0x3D4 =
    // m_detectionDistance, +0x3D8 = m_PerceptionCapacity, +0x3DC = m_targetLifeTime; +0x45C, +0x460,
    // +0x464, +0x3CD cleared
    void detectorReset();

    // The reflected fields (0x102594A0)
    i32 detectorType_ = 0;          // +0x378 m_DetectorType
    f32 detectionDistance_ = 0;     // +0x37C m_detectionDistance
    f32 detectionHeight_ = 0;       // +0x380 m_detectionHeight
    f32 sightAngle_ = 0;            // +0x38C m_SightAngle
    f32 targetLifeTime_ = 0;        // +0x390 m_targetLifeTime
    f32 flashLightRadius_ = 0;      // +0x398 m_detectFlashLight_Radius
    f32 visualDetection_[2] = {};   // +0x39C / +0x3A0 m_VisualDetection_Min / MaxDuration
    f32 soundDetection_[2] = {};    // +0x3A4 / +0x3A8 m_SoundDetection_Min / MaxDuration
    f32 smellDetection_[2] = {};    // +0x3AC / +0x3B0 m_SmellDetection_Min / MaxDuration
    u32 perceptionCapacity_ = 0;    // +0x3B8 m_PerceptionCapacity
    // The reset's copies (+0x3D0..+0x3DC) and the run-time state
    i32 savedType_ = 0;             // +0x3D0
    f32 savedDistance_ = 0;         // +0x3D4
    u32 capacity_ = 0;              // +0x3D8
    f32 savedLifeTime_ = 0;         // +0x3DC
    i32 omniscient_ = 0;            // (vt+0x150's mode)
    f32 omniscientTime_ = -1;       // (its duration)
};

}  // namespace rabbids
