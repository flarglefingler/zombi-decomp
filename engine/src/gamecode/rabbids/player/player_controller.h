#pragma once

#include "core/math.h"
#include "rabbids/behaviours/behaviour_manager.h"
#include "rabbids/state_machine.h"

// The PlayableActor's controller (the actor's +0x2F0, 0x1F8 bytes, vtable 0x1032AEEC; made by the
// actor's vt+0x100 = 0x100DD600, built by 0x100EB9C0 / 0x100EC890; base rabbids::Controller): its
// machine (+0x1B4) picks the player's locomotion. In the explore state (0xB) its update reads the
// move and look input and dispatches an event: 6 walk (state 0xF starts behaviour 0x18), 7 run
// (0x10 starts 0x2D), 8 idle (0xC, then 0xE starts 0x1B once stopped), 9 into a crouch area (0x11
// starts CrouchIn 0x45). Any behaviour that refuses the walk and the U-turn (the interactions, prio
// 5) sends it to state 8, which only reads the input. docs/player.md, The controller.
namespace rabbids {

class PlayableActor;
struct ControlInput;

class zd_PlayerController {
public:
    explicit zd_PlayerController(PlayableActor& actor);

    // vt+4 (0x100F4380): the keyboard input's cursor recentring (0x10004500), the machine's tick
    // (0x10014800), then the HUD's d-pad inventory (0x100EBD30)
    void update(f32 dt, const ControlInput& in);

    const zd_StateMachine& machine() const { return machine_; }
    // +0x198 / +0x19C: this frame's look (0x100EFA70), which the GamePad's aim view turns by
    // (0x101D6100)
    core::Vec2 look() const { return look_; }
    // +0x1AC: a U-turn was asked for and started; cleared by the first update without the request.
    // The look input (0x100EFA70) reads it
    bool uturnLatch() const { return uturnLatch_; }

private:
    // 0x100EBD30: with the game manager's HUD, the player manager's HUD flags (+0x11E8): without 2
    // or without the game flags' bit 6 (single player), with 4: displayWeaponEvent(0) and the d-pad
    // inventory emptied (0x1012EB30(0, 0, 0, 0, 0, 5, 5, 5, 5)), 4 cleared. [I] The other branch
    // (the asymmetric multiplayer's inventory through the GamePad's application 0xC) isn't mirrored
    void dpadInventoryUpdate();
    void exploreUpdate(f32 dt);    // 0xB's update (0x100ED280)
    void exploreExit();            // 0x100ED260
    void idleStoppedEnter(f32 dt); // 0xE's enter (0x100EE540)
    void walkState();              // 0xF's enter and update (0x100EE020)
    void runState();               // 0x10's update (0x100EE100)
    void crouchInState();          // 0x11's update (0x100ED620)
    void fallEnter();             // 0x100ED710: fatal-fall bookkeeping and behavior 0x29
    void forcedMoveUpdate();       // 9's update (0x100EE240)
    void lockedUpdate(f32 dt);     // 8's update (0x100EE2B0)
    void subStateExit();           // 0x100EDAE0: the handle released
    void ladderEnter();            // 7's enter (0x100EDA60)
    void ladderUpdate(f32 dt);     // 7's update (0x100EDB40)
    bool stopped() const;          // 0x100ED7E0
    // 0x100F1A90 (player_controller_weapon.cpp): the swing, the push, the weapon cycle and the aim
    void weaponControl(f32 dt);
    // 0x100F1A90's end (0x100F3507..0x100F388A): the reload's request (`drcReload`: the scope's
    // 0x10C held)
    void reloadControl(bool drcReload);
    // 0x100F1A90's weapon cycle (0x100F2F1E..0x100F3222, after the push): the wheel's presses kept
    // in the actor's m_SpoolableActions, then behaviour 0x25 (mode 0 the next melee weapon, 1 the
    // previous gun); `drcPress`: the scope's 0x10D pressed
    void cycleControl(bool drcPress);

    PlayableActor& actor_;          // +4
    zd_StateMachine machine_;       // +0x1B4
    zd_BehaviourHandle handle_;     // +0x1B0: the current sub-state's behaviour
    // +0x198 / +0x19C: the look input's (0x100EFA70, each frame it runs: the pad's turn this frame,
    // fmod 2π, with the mouse's, before the sensitivity); on a ladder the mouse's look offset,
    // accumulated over it (0x100EDB40; cleared by the reset only)
    core::Vec2 look_;
    bool uturnLatch_ = false;       // +0x1AC
    bool runLatch_ = false;         // +0x1F0: the run action changed since the run last started
    // The weapon part's (the constructor 0x100EB9C0: 0, 0, −1, −1)
    f32 attackTime_ = 0;            // +0x58: how long the attack has been held (−1 not held)
    f32 pushTime_ = 0;              // +0x5C: the push's held time, from −1.35 after an attack (its lock-out)
    zd_BehaviourHandle swing_;      // +0x88: the swing's behaviour (0x3F)
    f32 attackPress_ = -1.0f;       // +0x8C: TIME_Get at the attack's press, −1 none
    zd_BehaviourHandle push_;       // +0x94: the push's behaviour (0x2B)
    f32 pushPress_ = -1.0f;         // +0x98: TIME_Get at the push's press, −1 none
    i32 ammunitionAtShot_ = 0;      // +0x1F4: the weapon in use's ammunition when its shot started (0x100F2757)
    const ControlInput* in_ = nullptr;  // this frame's input
};

}  // namespace rabbids
