#pragma once

#include <memory>

#include "Abi/Handles.h"
#include "Rabbids/Behaviours/BehaviourManager.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Library/StateMachine.h"

// The zombie's brain: rabbids::BunnyActor's default controller (m_WhichController 0; constructor
// 0x100AFAD0, 0x170 bytes, vtable 0x103264C0; ours: the class's name isn't known), the actor's
// +0x2F0. A hierarchical machine of 27 states (built by its init 0x100B0D40; no tick transitions):
// its tick (0x100B2E20) and the states' updates dispatch events. A hub ("decide", 0x19) reads the
// detector (the best target, the perceived type, the point) and branches to idle (7), roaming or
// investigating a point (6), the detection reactions (0xE sight / sound, 0xD smell, 0xF the
// sleeper's wake-up, 0x10 not upright), engaging a target (5: the chase and the attack decision,
// 0x100B3160) and the scripted phases (0xA); a stuck zombie's tick sends it to its own state (9)
// and does nothing else. Each state starts one behaviour of the zombies' table
// through one handle (+0x58) and goes back to the hub once it ends. The attack stops at its first
// step here: the prepare-punch (0x1A) and prepare-grab (0x13) states are entered but start no
// behaviour (package 9's). Fields: +0x48 the actor, +0x4C its home, +0x58 the handle, +0x5C the
// target (an object reference), +0x60 / +0x6C / +0x70 the point, its validity and the stimulus it
// came from, +0x74 a time, +0x78 / +0x79 / +0x7A the flags, +0x7C the move command, +0x144 the
// scripted phase, +0x148..+0x150 the idle's timers, +0x155 the roaming centre's reset, +0x156 the
// roaming voice, +0x164 the phase's time, +0x16C the look-around's duration.
// docs/gameplay/zombies.md 4.
// Was: BunnyController.h (wave 4.2); the parts of the states are BunnyController.cpp (the core, the finishing blow, the
// scream, the spit, the stuck zombie's state, the teleport) and BunnyControllerStates.cpp (the others).
namespace Rabbids {

class BunnyActor;
class Entity;
class Behaviour;

class BunnyController {
public:
    explicit BunnyController(BunnyActor& actor);  // 0x100AFAD0
    ~BunnyController();

    // vt+8 (0x100B0D40): the actor and its home, the handle and the target cleared, a stay command,
    // the machine built and started (on 0x12), the detector reset (0x102584A0), the actor's idle
    // wait +0xE54 = 1, the roaming centre to reset (+0x155)
    void init();

    // +0x157: the player's grabber slot is this zombie's (the enemy manager's attacking state)
    bool grabberHeld() const { return grabberHeld_; }

    // vt+4 (0x100B2E20)
    void tick(f32 dt);

    // vt+0xC (0x100B22E0): the point forgotten (+0x6C, +0x70, the detector's roaming point)
    void pointForget();

    // The finishing blow's (Rabbids/Zombies/BunnyController/BunnyController.cpp; docs/gameplay/melee.md 6):
    // 0x10096320, its begin: the handle's behaviour killed (0x10097990 with 1) and let go, event 9
    // (state 8, the freeze); 0x100990E0, its end: the same with 0, event 0x12 (the active state)
    void finishHimFreeze();
    void finishHimRelease();

    // 0x100963E0 (the screamer's scream wakes the sleepers near him): with the scripted phases
    // (state 0xA) active and the first puppet lying (category 6), the hub (0x19)
    bool sleeperWake();

    // Tools
    const StateMachine& machine() const { return machine_; }
    const BehaviourHandle& handle() const { return handle_; }

    // 0x100B0480: the target's entity (+0x5C); with `alive`, none for a dead playable one
    Entity* target(bool alive) const;

    // +0x5C: the target's object reference (the actor's 0x10096700 hands out a new reference to it)
    OBJRef* targetRef() const { return target_; }
    bool pointValid() const { return pointValid_; }
    Gear::Vec3 point() const { return point_; }
    u32 pointStimulus() const { return pointStimulus_; }
    u32 phase() const { return phase_; }

private:
    // vt+0x24 (0x100B4500): a stimulus of `mask` that brings something new: a best target other
    // than the current one, or with neither a point that isn't the kept one
    bool fresh(u32 mask) const;

    // vt+0x28 (0x100B0350 -> the detector's 0x10258260)
    Entity* bestTarget(bool playersOnly, bool playersFirst) const;

    // 0x1000B810 on +0x5C: the target's object reference, released first
    void targetSet(const Entity* entity);

    // 0x100B2CA0: the target let go, then `entity` taken unless `onlyIfAlive` and its actor (vt+0xAC) is dead
    void targetTake(Entity* entity, bool onlyIfAlive);

    // The behaviour started resumable into the handle (0x10253DA0, 0x100942F0)
    void start(std::unique_ptr<Behaviour> behaviour);

    // 0x10097990 on the handle (the record kept), then the handle released (0x100942F0)
    void handleKill(bool clearResumable);

    // 0x10259F00, then a stay (0x1025A460: the actor's position within 1e-4, arriving at 0) at the
    // full speed (0x1025A5B0(1)), both orientations to default (0x1025A520)
    void commandStay();
    bool actorCrossing(bool both) const;

    // 0x100B2E20's part for every zombie but a stuck one: the detector's flag, the interruptions,
    // the jammer's teleport and the screamer's scream
    void tickDecide(f32 dist);

    // The states (enter / exit / update; the machine's ids)
    void interruptedEnter();    // 0x12: 0x100B7D20
    void idleEnter();           // 7: 0x100B8F00
    void idleUpdate(f32 dt);    // 0x100B6730
    void activeEnterExit();     // 0x11: 0x100B6A60
    void activeUpdate(f32 dt);  // 0x100B4590
    void hubUpdate();           // 0x19: 0x100B4880
    void phaseEnter();          // 0xA: 0x100B8980 -> 0x100B2570
    void phaseStart();          // 0x100B2570
    void phaseUpdate();         // 0x100B58A0
    void phaseExit();           // 0x100B6940
    void goToEnter();           // 6: 0x100B8990
    std::unique_ptr<Behaviour> goToBehaviour();  // vt+0x14 (0x100B00A0)
    void goToUpdate();          // 0x100B5C00
    void goToExit();            // 0x100B6960
    void engageEnter();         // 5: 0x100B6FF0 -> vt+0x18 (0x100AFE40)
    void engageUpdate();        // 0x100B4860 -> vt+0x1C (0x100B3160)
    void engageDecide();        // 0x100B3160
    void backOffEnter();        // 0xC: 0x100B6AA0
    void backOffUpdate();       // 0x100B4720
    void reactEnter();          // 0xE: 0x100B7000
    void reactUpdate();         // 0x100B4CD0
    void smellEnter();          // 0xD: 0x100B7630
    void smellUpdate();         // 0x100B4FC0
    void sleeperEnter();        // 0xF: 0x100B7460
    void sleeperUpdate();       // 0x100B4D90
    void notUprightEnter();     // 0x10: 0x100B6E10
    void notUprightUpdate();    // 0x100B47F0
    void preparePunchEnter();   // 0x1A: 0x100B8350
    void preparePunchUpdate();  // 0x100B5620
    void punchEnter();          // 0x1B: 0x100B8640
    void punchUpdate();         // 0x100B5740
    void punchExit();           // 0x100B68D0
    void prepareGrabEnter();    // 0x13: 0x100B8030
    void prepareGrabUpdate();   // 0x100B54F0
    bool tryEnvironmentGrab(PlayableActor& player, bool crawling);
    void environmentGrabStart(i32 event);
    void grabStart();           // 0x100B0510: the transition 0x13 -> 0x14's action
    void grabEnter();           // 0x14: 0x100B7C60

    // 0x1D, the spitter's spit (BunnyController.cpp): 0x100B8A30, 0x100B5EE0 (no exit)
    void spitEnter();
    void spitUpdate();

    // 0x1C, the radar jammer's teleport (BunnyController.cpp): 0x100B7DD0, 0x100B5430
    void teleportEnter();
    void teleportUpdate();

    // 0x1E, the screamer's scream (BunnyController.cpp): 0x100B87C0, 0x100B68F0, 0x100B5820
    void screamEnter();
    void screamExit();
    void screamUpdate();

    // 9, the stuck zombie's (BunnyController.cpp): 0x100B8D70, 0x100B6A50, 0x100B6080
    void stuckEnter();
    void stuckExit();
    void stuckUpdate();

    // State 0x11's update (0x100B4590): the jammer's re-attack once she's back
    void reattackUpdate(f32 dt);

    // The engage state's spitter branch (0x100B38FC): true when it took the frame
    bool engageSpit(Entity* targetEntity, f32 distance, bool crawling, bool hitOk);
    void grabUpdate();          // 0x100B5380
    void grabExit();            // 0x100B68C0

    // 0x100B2300 / 0x100B2420: the grabber's / puncher's slot taken and the player holding this one
    bool slotHeld(bool grabber) const;

    // 0x100B2AC0 / 0x100B2BB0: the grabber's / puncher's slot taken or given back
    void slotSet(bool grabber, bool on);
    void unmirroredEnter(i32 state);  // the wolf trap's states 0x16 / 0x17, whose behaviours aren't mirrored
    void finishHimEnter();      // 8: 0x100B7BA0 (Rabbids/Zombies/BunnyController/BunnyController.cpp)

    BunnyActor& actor_;              // +4, +0x48
    StateMachine machine_;        // +8
    Gear::Vec3 home_;                // +0x4C
    BehaviourHandle handle_;      // +0x58
    OBJRef* target_ = nullptr;    // +0x5C
    Gear::Vec3 point_;               // +0x60
    bool pointValid_ = false;        // +0x6C
    u32 pointStimulus_ = 0;          // +0x70
    f32 time_ = 0;                   // +0x74
    bool armed_ = false;             // +0x78
    bool grabberHeld_ = false;       // +0x157
    bool puncherHeld_ = false;       // +0x158
    bool stuckEntered_ = false;      // +0x159: state 9 entered (the stuck zombie's)
    bool noReact_ = false;           // +0x79
    bool phaseReact_ = false;        // +0x7A
    EntityCommand command_;       // +0x7C
    u32 phase_ = 0;                  // +0x144
    f32 idle_[3] = {0, 0, 0};        // +0x148, +0x14C, +0x150
    bool trapLatch_ = false;         // +0x154
    bool roamCentreReset_ = false;   // +0x155
    bool roamVoice_ = false;         // +0x156
    f32 reappear_ = -1;              // +0x15C: the re-attack's clock, −1 off
    OBJRef* reappearTarget_ = nullptr;  // +0x160: the target she left
    f32 phaseTime_ = 0;              // +0x164
    u32 stuckStep_ = 0;              // +0x168: state 9's step
    f32 lookAround_ = -1;            // +0x16C
};

}  // namespace Rabbids
