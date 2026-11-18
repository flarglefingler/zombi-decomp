#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Behaviours/BehaviourManager.h"
#include "Rabbids/Library/StateMachine.h"

// The PlayableActor's controller (the actor's +0x2F0, 0x1F8 bytes, vtable 0x1032AEEC; made by the
// actor's vt+0x100 = 0x100DD600, built by 0x100EB9C0 / 0x100EC890; base rabbids::Controller): its
// machine (+0x1B4) picks the player's locomotion. In the explore state (0xB) its update reads the
// move and look input and dispatches an event: 6 walk (state 0xF starts behaviour 0x18), 7 run
// (0x10 starts 0x2D), 8 idle (0xC, then 0xE starts 0x1B once stopped), 9 into a crouch area (0x11
// starts CrouchIn 0x45). Any behaviour that refuses the walk and the U-turn (the interactions, prio
// 5) sends it to state 8, which only reads the input. docs/player.md, The controller.
namespace Rabbids {

class PlayableActor;
struct ControlInput;

class PlayerController {
public:
    explicit PlayerController(PlayableActor& actor);

    // vt+4 (0x100F4380): the keyboard input's cursor recentring (0x10004500), the machine's tick
    // (0x10014800), then the HUD's d-pad inventory (0x100EBD30)
    void update(f32 dt, const ControlInput& input);

    const StateMachine& machine() const { return machine_; }

    // +0x198 / +0x19C: this frame's look (0x100EFA70), which the GamePad's aim view turns by
    // (0x101D6100)
    Gear::Vec2 look() const { return look_; }

    // +0x180: the look stick as 0x100EFA70 last read it, after the calibration curve (0x100E33B0); the
    // explore's and the locked state's updates copy it into the actor's +0xC24 (the camera's lag reads it)
    Gear::Vec3 rawLook() const { return rawLook_; }

    // +0x1C: the fraction of this frame's turn (the pad's, the mouse apart) that the stick's own rate makes
    // up once the assist's slow-down and strafe tracking are in (0x100EFA70's end); 1 without the assist
    f32 turnFactor() const { return turnFactor_; }

    // +0x24: the assist's strafe tracking, the bearing change (rad) of the best target from the player's own
    // move this frame (0x100EFA70), which takes the yaw the other way
    f32 strafe() const { return strafe_; }

    // +0x18: the assist's strength (the look stick's factor × the best score × its blend, +0x20)
    f32 assist() const { return assist_; }
    f32 assistBlend() const { return assistBlend_; }                  // +0x20
    bool snapOn() const { return snapOn_; }                           // +0x28
    f32 snapTimer() const { return snapTimer_; }                      // +0x2C
    f32 yawRate() const { return yawRate_; }                          // +0xB8
    f32 pitchRate() const { return pitchRate_; }                      // +0xB4

    // +0x1AC: a U-turn was asked for and started; cleared by the first update without the request.
    // The look input (0x100EFA70) reads it
    bool uturnLatch() const { return uturnLatch_; }

    // 0x100EFA70(run, move stick, look stick, target): the look input, called by the explore's update
    // (0x100ED280) and the locked state's (0x100EE2B0) after the move input (0x100EEBC0), whose blended
    // stick it takes as `moveStick`. It reads the look stick (`input.padLook`), maps it through the rotation
    // tweaks' curves, springs and ramp timers into the turn rates (+0xB4 / +0xB8), applies the aim
    // assist (the aiming help manager's best target: the slow-down, the strafe tracking, the snap) and
    // gives the actor its yaw and pitch input (+0x880, +0x894) and the controller its look (+0x198 /
    // +0x19C). The callers read neither its look stick nor its target out (locals of theirs).
    // PlayerControllerLook.cpp
    void lookInput(bool run, const Gear::Vec3& moveStick, const ControlInput& input);

private:
    // 0x100EE8B0 (vt+8, which the actor's controller set, 0x10255990, runs once the controller is linked): the
    // look's state back to its start. The constructor (0x100EB9C0) leaves +0x18 0, +0x1C 1, +0x20 0, +0x24 0
    // and the +0xBC, +0xC0, +0x10C, +0x110 and +0x118 it doesn't reset
    void reset();

    // 0x100F4460: the turn rates' targets (+0xC0 yaw, +0xBC pitch), whose springs (+0xFC / +0x100, +0x104 /
    // +0x108) start over when a target changes
    void targetsSet(f32 yaw, f32 pitch);

    // 0x100EE740: the stick's angle from +X folded to 0..90 degrees through rotationPadValueFromAngle (0 without
    // the curve), unfolded, the stick being the vector of `length` along +X turned by it; returns the curve's value
    f32 angleRemap(Gear::Vec3& stick, f32 length, bool aiming);

    // 0x100EBD30: with the game manager's HUD, the player manager's HUD flags (+0x11E8): without 2
    // or without the game flags' bit 6 (single player), with 4: displayWeaponEvent(0) and the d-pad
    // inventory emptied (0x1012EB30(0, 0, 0, 0, 0, 5, 5, 5, 5)), 4 cleared. [I] The other branch
    // (the asymmetric multiplayer's inventory through the GamePad's application 0xC) isn't mirrored
    void dpadInventoryUpdate();
    void exploreUpdate(f32 dt);     // 0xB's update (0x100ED280)
    void exploreExit();             // 0x100ED260
    void idleStoppedEnter(f32 dt);  // 0xE's enter (0x100EE540)
    void walkState();               // 0xF's enter and update (0x100EE020)
    void runState();                // 0x10's update (0x100EE100)
    void crouchInState();           // 0x11's update (0x100ED620)
    void fallEnter();               // 0x100ED710: fatal-fall bookkeeping and behavior 0x29
    void forcedMoveUpdate();        // 9's update (0x100EE240)
    void lockedUpdate(f32 dt);      // 8's update (0x100EE2B0)
    void subStateExit();            // 0x100EDAE0: the handle released
    void ladderEnter();             // 7's enter (0x100EDA60)
    void ladderUpdate(f32 dt);      // 7's update (0x100EDB40)
    bool stopped() const;           // 0x100ED7E0

    // 0x100F1A90 (PlayerControllerWeapon.cpp): the swing, the push, the weapon cycle and the aim
    void weaponControl(f32 dt);

    // 0x100F1A90's end (0x100F3507..0x100F388A): the reload's request (`drcReload`: the scope's
    // 0x10C held)
    void reloadControl(bool drcReload);

    // 0x100F1A90's weapon cycle (0x100F2F1E..0x100F3222, after the push): the wheel's presses kept
    // in the actor's m_SpoolableActions, then behaviour 0x25 (mode 0 the next melee weapon, 1 the
    // previous gun); `drcPress`: the scope's 0x10D pressed
    void cycleControl(bool drcPress);

    PlayableActor& actor_;    // +4
    StateMachine machine_;    // +0x1B4
    BehaviourHandle handle_;  // +0x1B0: the current sub-state's behaviour

    // +0x198 / +0x19C: the look input's (0x100EFA70, each frame it runs: the pad's turn this frame,
    // fmod 2π, with the mouse's, before the sensitivity); on a ladder the mouse's look offset,
    // accumulated over it (0x100EDB40; cleared by the reset only)
    Gear::Vec2 look_;
    bool uturnLatch_ = false;  // +0x1AC

    // 0x100EFA70's state (docs/player.md, The pad; docs/gameplay/firearms.md 7.4)
    f32 assist_ = 0;                // +0x18: the assist's strength this frame
    f32 turnFactor_ = 1;            // +0x1C
    f32 assistBlend_ = 0;           // +0x20: the assist's blend, 0 out to 1 in
    f32 strafe_ = 0;                // +0x24: the strafe tracking
    bool snapOn_ = false;           // +0x28: the snap has a target
    f32 snapTimer_ = 0;             // +0x2C: how long the snap has been going (s)
    OBJRef* snapTarget_ = nullptr;  // +0x30: the snap target's object
    Gear::Vec2 stick_;              // +0x9C / +0xA0: the look stick after the rotation tweaks' angle remap
    Gear::Vec2 stickPrevious_;      // +0xA4 / +0xA8: the last frame's
    f32 pitchRate_ = 0;             // +0xB4: the smoothed turn rates (rad/s)
    f32 yawRate_ = 0;               // +0xB8
    f32 pitchTarget_ = 0;           // +0xBC: what the springs below ease the rates toward
    f32 yawTarget_ = 0;             // +0xC0
    f32 timeAlongX_ = 0;  // +0xD8: how long the stick has been pushed along X (|x| from 0.9), along Y (+0xE0)
    bool alongYDone_ = false;  // +0xDC: the Y timer reached TimeSameDirectionFor (the X's clears it)
    f32 timeAlongY_ = 0;  // +0xE0
    bool alongXDone_ = false;  // +0xE4: the X timer reached it

    // The damped springs (0x100EFA70: 1 / (1 + f + 0.48 f² + 0.235 f³), f = 10 dt): a position and a velocity
    f32 springTurn_ = 1;  // +0xF4 / +0xF8: the change of direction / of aim (the position here, the velocity below)
    f32 springTurnVelocity_ = 0;  // (the velocity of the one above)
    f32 springYaw_ = 1;  // +0xFC / +0x100
    f32 springYawVelocity_ = 0;  // (the velocity of the one above)
    f32 springPitch_ = 1;  // +0x104 / +0x108
    f32 springPitchVelocity_ = 0;  // (the velocity of the one above)
    f32 rampYaw_ = 0;  // +0x10C / +0x110: the acceleration timers (s)
    f32 rampPitch_ = 0;
    f32 stickLengthPrevious_ = 0;  // +0x114: the last frame's stick length
    bool aimingPrevious_ = false;  // +0x118
    f32 uturnMask_ = 1;  // +0x168: 0 while a U-turn's latch holds the pad's yaw out of the turn
    f32 uturnMaskYaw_ = 0;  // +0x16C: what that yaw is then (0)
    Gear::Vec3 rawLook_;  // +0x180

    // +0x1A0: the flags 0x100EFA70 tests (1 no 90-degree timers, 2 / 4 / 8 / 0x20 the ramp's and the
    // spring's variants, 0x10 the remaps instead of the speed curves): the Wii U pad's. The PC controller
    // never sets any (0x100EE8B0 and 0x100F4AD4's copy write 0; no other store in the DLL)
    u32 flags_ = 0;
    bool runLatch_ = false;  // +0x1F0: the run action changed since the run last started

    // The weapon part's (the constructor 0x100EB9C0: 0, 0, −1, −1)
    f32 attackTime_ = 0;  // +0x58: how long the attack has been held (−1 not held)
    f32 pushTime_ = 0;  // +0x5C: the push's held time, from −1.35 after an attack (its lock-out)
    BehaviourHandle swing_;  // +0x88: the swing's behaviour (0x3F)
    f32 attackPress_ = -1.0f;  // +0x8C: TIME_Get at the attack's press, −1 none
    BehaviourHandle push_;  // +0x94: the push's behaviour (0x2B)
    f32 pushPress_ = -1.0f;  // +0x98: TIME_Get at the push's press, −1 none
    i32 ammunitionAtShot_ = 0;  // +0x1F4: the weapon in use's ammunition when its shot started (0x100F2757)
    const ControlInput* in_ = nullptr;  // this frame's input
};

}  // namespace Rabbids
