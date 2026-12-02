#pragma once

#include <vector>

#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Weapons/DamageInfo.h"

// rabbids::ActorDetector (hash 0xB2130377, size 0x468, registration 0x102594A0, constructor
// 0x102579E0, vtable 0x10345F80; base rabbids::Actor): an actor that perceives, the zombie's base
// (rabbids::BunnyActor). Its fields: the detector's type, distance, height and half-angle, the
// memory, the torch's radius, the reactions' durations and the perception capacity. Its state: a
// slot per player (detected, the memory's timer), the attacker and the perceived stimulus' entity,
// its position, type and priority, the roaming destination, the interest point's wait, and the
// habituation list. The brain reads it (the best target, the perceived type, the point) and runs it
// (+0x3CC, from the brain's tick). The reset (0x10259420) keeps the type, the distance, the
// capacity and the memory at +0x3D0 .. +0x3DC, which the omniscience switch (vt+0x150, 0x10257E80)
// restores. docs/gameplay/zombies.md 5.
namespace Rabbids {

class PlayableActor;
struct Player;

class ActorDetector : public Actor {
public:
    ActorDetector(const reflx::View& values, const char* className);

    i32 detectorType() const { return m_DetectorType; }        // +0x378 m_DetectorType
    f32 detectionDistance() const { return m_detectionDistance; }  // +0x37C m_detectionDistance
    f32 detectionHeight() const { return m_detectionHeight; }  // +0x380 m_detectionHeight
    f32 sightAngle() const { return m_SightAngle; }            // +0x38C m_SightAngle (degrees, a half angle)
    f32 targetLifeTime() const { return m_targetLifeTime; }    // +0x390 m_targetLifeTime
    u32 perceptionCapacity() const { return capacity_; }      // +0x3B8: the capacity the detector uses
    f32 visualDetection(i32 index) const { return m_VisualDetection_Min[index]; }  // +0x39C / +0x3A0
    f32 soundDetection(i32 index) const { return m_SoundDetection_Min[index]; }    // +0x3A4 / +0x3A8
    f32 smellDetection(i32 index) const { return m_SmellDetection_Min[index]; }    // +0x3AC / +0x3B0

    // 0x10258BC0 (capacity, `keep`): the capacity the detector uses (+0x3B8), with `keep` also its
    // saved copy (+0x3D8)
    void capacitySet(u32 capacity, bool keep);

    // vt+0x150 (0x10257E80): the omniscience mode (1 every live player detected, 2 blind and deaf,
    // else the saved type and capacity) for a duration (−1: for good)
    void omniscientSet(i32 mode, f32 duration);
    i32 omniscient() const { return omniscient_; }

    // --- What the brain reads (docs/gameplay/zombies.md 5.6) ---
    // 0x10258260(players only, players first): the first detected player slot's actor (flag 8
    // without 4); else, unless `playersOnly`, the attacker (+0x410; with `playersFirst` only when no
    // player); else the perceived stimulus' entity (+0x414; a player's, m_type 0x15, with
    // `playersOnly`); none while a stimulus or a roaming point is held with a priority over 4
    Entity* bestTarget(bool playersOnly, bool playersFirst) const;

    // 0x102583B0: a detected player, or (unless `playersOnly`) the attacker, or the stimulus' entity
    bool hasTarget(bool playersOnly) const;
    u32 perceived() const { return perceived_; }   // +0x434: 0x100 seen, 2 torch, or the stimulus' type
    i32 perceivedPriority() const { return priority_; }  // +0x438

    // 0x100B0390: the perceived stimulus' position (+0x41C, with +0x462) or else the roaming
    // destination (+0x428, with +0x463); false with neither (`out` untouched)
    bool pointGet(Gear::Vec3* out) const;

    // The roaming destination (+0x428 / +0x463: 0x10096480 sets it, 0x100986D0 clears it)
    void roamPointSet(Gear::Vec3 point) {
        roamPoint_ = point;
        roamValid_ = true;
    }

    void roamPointClear() { roamValid_ = false; }

    // 0x10258BE0 / 0x10258380: the interest point's wait (+0x465 the flag, +0x44C the time, +0x450
    // the sight)
    void waitSet(bool on, f32 time, Gear::Vec3 sight) {
        waitFlag_ = on;
        waitTime_ = time;
        waitSight_ = sight;
    }

    bool waitGet(Gear::Vec3* sight, f32* time) const {
        *sight = waitSight_;
        *time = waitTime_;
        return waitFlag_;
    }

    // +0x3CC: the detector runs this frame (the brain's tick writes it for the next frame)
    void detectorRunSet(bool on) { run_ = on; }
    bool detectorRun() const { return run_; }

    // 0x102584A0: the perception's state reset (the brain's init, the jammer's teleport)
    void perceptionReset();

    // 0x102589B0: what it perceives forgotten (the jammer's teleport): each player's slot's
    // detection (flags 4 and 8 off, its distance and timer 0), the attacker (+0x410), the
    // perceived bits (+0x434) and the stimulus' entity (+0x414)
    void perceptionForget();

    // 0x10258C20: a player target's chase flag (its slot's flag 0x10) from the chase's path
    void chaseFlagSet(const Entity* target, bool on);

    // +0x464: a one-shot torch detection on the next update (the jammer's reappearance)
    void forceTorchSet() { forceTorch_ = true; }

    // --- The perception (Rabbids/Entity/ActorDetector.cpp) ---
    // vt+0x204 (0x10258C60): the timed omniscience's end, the perceived stimulus (the interest
    // manager's selection through the inhibition zones), then each valid player: a detected one's
    // memory (lost after m_targetLifeTime without a line of sight once past the recheck delay, then
    // a last-known-position stimulus), an undetected one seen by the detector's type or lit by the
    // torch; an attacker that dies forgotten
    void perceptionUpdate(f32 dt);

    // 0x102592E0: the habituation list's timers and probabilities, the spent entries dropped
    void ignoreDecay(f32 dt);

    // 0x10257CA0: an emitter's stimuli of that type habituated (for `duration`, then fading at
    // `rate` a second)
    void ignoreAdd(OBJRef* emitter, u32 type, f32 rate, f32 duration);

    // 0x10295BF0: a stimulus of that emitter and type ignored this time (a random draw under the
    // entry's probability)
    bool ignored(OBJRef* emitter, u32 type) const;

    // 0x10258A50: the perceived type and the stimulus' entity (+0x414)
    void stimulusEntitySet(const Entity* entity, u32 type);

    // The selection's end (0x102955A0): the stimulus' position, heard (+0x462), type, priority
    void stimulusSet(Gear::Vec3 position, u32 type, i32 priority);

    // 0x10258600: a clear line from 1 m above the feet to 1 m above the target's, within the half
    // angle of the look (not tested at π)
    bool lineOfSight(const Actor& target, f32 halfAngle) const;

    // 0x10257F20: the player's torch on its high beam lights the eye within m_detectFlashLight_Radius
    bool torchSees(f32 distance, const PlayableActor* player) const;

    // A player's slot (+0x3E0 + 12i): its horizontal distance when detected, the memory's timer and
    // the flags (8 detected, 4 cleared on detection, 0x10 the chase's)
    struct Slot {
        f32 distance = 0;
        f32 timer = 0;
        u32 flags = 0;
    };

    const Slot& slot(i32 index) const { return slots_[index]; }

    // 0x10258810's part after the paf's dispatch: with no target (0x102583B0), a living player who
    // sent it is detected at once (its slot: flag 8, the timer 0, the distance: the horizontal one
    // with the zombie's own height instead of the difference, docs/known-bugs.md #61); with one, a
    // sender that isn't a player becomes the attacker (+0x410)
    void attackerLearn(const DamageInfo& paf);

protected:
    // 0x10258AA0: the valid players' slots detected (`detect`) or forgotten
    void playersDetect(bool detect);

    // The controller's vt+0xC (its point forgotten), when the players are forgotten
    virtual void controllerForget() {}

    // The reset's part (0x10259420, after the Actor's 0x10256AC0): +0x3D0 = m_DetectorType, +0x3D4 =
    // m_detectionDistance, +0x3D8 = m_PerceptionCapacity, +0x3DC = m_targetLifeTime; +0x45C, +0x460,
    // +0x464, +0x3CD cleared
    void detectorReset();

    // The reflected fields (0x102594A0)
    i32 m_DetectorType = 0;          // +0x378 m_DetectorType
    f32 m_detectionDistance = 0;     // +0x37C m_detectionDistance
    f32 m_detectionHeight = 0;       // +0x380 m_detectionHeight
    MathCurve* m_DistancebyDotProductCurve = nullptr;  // +0x384 m_DistancebyDotProductCurve
    f32 m_SightAngle = 0;            // +0x38C m_SightAngle
    f32 m_targetLifeTime = 0;        // +0x390 m_targetLifeTime
    f32 m_detectFlashLight_Radius = 0;      // +0x398 m_detectFlashLight_Radius
    f32 m_VisualDetection_Min[2] = {};   // +0x39C / +0x3A0 m_VisualDetection_Min / MaxDuration
    f32 m_SoundDetection_Min[2] = {};    // +0x3A4 / +0x3A8 m_SoundDetection_Min / MaxDuration
    f32 m_SmellDetection_Min[2] = {};    // +0x3AC / +0x3B0 m_SmellDetection_Min / MaxDuration
    bool m_DisplayDetectionZone = false;      // +0x3B4 m_DisplayDetectionZone
    u32 perceptionCapacity_ = 0;    // m_PerceptionCapacity as the data has it
    u32 capacity_ = 0;              // +0x3B8: the capacity used (m_PerceptionCapacity's field)

    // The run-time state
    i32 timedSavedType_ = 0;        // +0x3C4: the type a timed omniscience restores
    f32 omniTimer_ = -1;            // +0x3C8
    bool run_ = false;              // +0x3CC
    bool omniscientCalled_ = false; // +0x3CD
    i32 savedType_ = 0;             // +0x3D0
    f32 savedDistance_ = 0;         // +0x3D4
    u32 savedCapacity_ = 0;         // +0x3D8
    f32 savedLifeTime_ = 0;         // +0x3DC
    Slot slots_[4];                 // +0x3E0
    OBJRef* attacker_ = nullptr;        // +0x410
    OBJRef* stimulusEntity_ = nullptr;  // +0x414
    Gear::Vec3 stimulusPos_;        // +0x41C
    Gear::Vec3 roamPoint_;          // +0x428
    u32 perceived_ = 0;             // +0x434
    i32 priority_ = 0;              // +0x438

    // +0x43C: the habituation list {emitter, type, timer, duration, probability, rate}
    struct Ignore {
        OBJRef* emitter = nullptr;
        u32 type = 0;
        f32 timer = 0, duration = 0, probability = 1, rate = 0;
    };

    std::vector<Ignore> ignore_;
    f32 waitTime_ = 0;              // +0x44C
    Gear::Vec3 waitSight_;          // +0x450
    f32 recheck_ = 0;               // +0x45C
    bool hasMemory_ = false;        // +0x460
    bool detectAllPending_ = false; // +0x461
    bool heard_ = false;            // +0x462
    bool roamValid_ = false;        // +0x463
    bool forceTorch_ = false;       // +0x464
    bool waitFlag_ = false;         // +0x465
    i32 omniscient_ = 0;            // (vt+0x150's last mode, tools)

    // Ours (co-op): the player a zombie chases on the host, kept until another is nearer by a margin
    mutable Entity* coopTarget_ = nullptr;

    // Ours (co-op, coop.md 12.23): bestTarget's players on the host, the nearest detected one (with the margin)
    Entity* coopNearestPlayer() const;

    friend class InterestManager;

private:
    // The steps of perceptionUpdate (vt+0x204, 0x10258C60), in the order it runs them. PerceptionFrame is what
    // one run reads once at its start (defined in ActorDetector.cpp).
    struct PerceptionFrame;

    void omniscienceTimerTick(f32 dt);
    u32 stimulusSelect();
    void playersBlind(i32 count);
    void playersPerceive(Player* const* players, i32 count, u32 bits, f32 dt);
    void playerPerceive(Slot& slot, PlayableActor* player, const PerceptionFrame& frame);
    void detectedPlayerMemory(Slot& slot, PlayableActor* player, const PerceptionFrame& frame);
    bool sightDetects(PlayableActor& player, const PerceptionFrame& frame, f32 dx, f32 dy, f32 dz, f32 distance) const;
    void attackerForgetIfDying();
};

}  // namespace Rabbids
