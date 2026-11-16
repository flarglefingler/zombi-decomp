#pragma once

#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Behaviours/ActionBehaviours.h"

// PlayerArms: the player's behaviours that hold the weapon up and move the arms' actions.
//   BehaviourAim         (0x32)  the aim: raises the weapon and holds it up while the aim key is held
//   BehaviourAimEnd      (0x33)  the end of the aim: done at once, it displaces the aim (whose stop lowers the weapon)
//   BehaviourArms        (0x12)  the arms' locomotion action (weapon move / wait, crouch move / wait)
//   BehaviourArmsAim     (0x13)  the arms while aiming (iron-sight move / wait)
//   BehaviourAfterRaise  (0x48)  holds the arms' channel while the take-out plays after a raise
// Was: behaviour_aim.h / behaviour_aim.cpp, behaviour_aim_end.h, behaviour_arms.h / behaviour_arms.cpp,
//      behaviour_arms_aim.h / behaviour_arms_aim.cpp, behaviour_after_raise.h / behaviour_after_raise.cpp.
// Specified in docs/player.md (Behaviours, Interactions), docs/gameplay/melee.md 3.2 and
// docs/gameplay/firearms.md 3.4. The source file has the actions' names; each class comment below keeps its
// addresses.
namespace Rabbids {

// The player's aim, behaviour 0x32 (vtable 0x1031A9A0, made by 0x100EB600; prio 3, channels 0x31,
// blocked 0x30): with a weapon in hand and action 7 (aim) held, the weapon raised (47
// Weapon_Pickaxe_NeutreToAim for the bat) and held up while the aim lasts: the actor aiming
// (0x100DC1F0: the behaviours' channel 0x40, which the swing needs), the gait 2 and the puppet's
// category 5; its stop lowers it (48 AimToNeutre). The controller starts it and the aim's end
// (behaviour 0x33) ends it. docs/gameplay/melee.md 3.2.
class BehaviourAim final : public Behaviour {
public:
    i32 id() const override { return kBehaviourAim; }

    // +8: the way it starts (the controller's: 1 from a fire-arm's reload, else 2; 0 the take-out's)
    void modeSet(i32 startMode) { mode_ = startMode; }

    // 0x100F6AD0
    void enter(bool resumed) override;

    // 0x100FA8F0
    i32 update(f32 dt, bool abort) override;

    // 0x100F8C10
    i32 stop(i32 reason) override;

private:
    i32 mode_ = 2;      // +8
    f32 blend_ = 1.0f;  // +0xC: the take-out's blend into the aim (mode 0)
    bool hud_ = false;  // +0x10: the DRC's aim application shown
};

// The aim's end, behaviour 0x33 (vtable 0x1031A9D4, made by 0x100EB660; prio 3, channels 0,
// blocked 0x50): started by the controller when the aim is no longer asked for, it displaces the
// aim (0x32, whose stop lowers the weapon) and is done at once (its update 0x1000E9D0 returns 1).
// docs/gameplay/melee.md 3.2.
class BehaviourAimEnd final : public Behaviour {
public:
    i32 id() const override { return kBehaviourAimEnd; }

    // 0x1000E9D0
    i32 update(f32, bool) override { return kDone; }
};

// Behaviour 0x12 (vtable 0x1031A424, 0x1C bytes, made by 0x100D8510; prio 1, channels 0x11,
// blocked 0x10): the arms' locomotion action. The actor starts it every frame it may (vt+0x48);
// each update asks the puppet for 38 Weapon_Move while it moves on the ground, 39
// Weapon_Wait_WithBreathless otherwise, or 211 / 210 Crouch_Move / Crouch_Wait while Crouched runs
// in a crouch area. Any behaviour holding channel 0x10 with a higher priority (the run, the
// interactions, the aim) displaces it. Its enter and exit are the action behaviours' (0x1000E600,
// 0x1000E720). docs/player.md, Behaviours; docs/formats/animation.md 5.4.
class BehaviourArms final : public BehaviourAction {
public:
    i32 id() const override { return kBehaviourArms; }
    i32 update(f32 dt, bool abort) override;     // 0x1000E8A0
};

// Behaviour 0x13 (vtable 0x1031A458, 0x1C bytes, made by 0x100D84B0; prio 2, channels 0x40,
// blocked 0x40): the arms while aiming. The actor starts it every frame it may, before 0x12
// (playable_actor_behaviours.cpp); only the aim sets its channel 0x40 (0x100DC1F0), so it runs
// beside the aim behaviour, and the shot (0x20, prio 4) displaces it. Each update asks the puppet
// for 43 IronSight_Move while it moves on the ground, else 42 IronSight_Wait, unless the raise
// (47, 51, 62), the reload's return to the aim (93, 94) or a shot (40) is still playing or
// pending. The melee kit has no 42 / 43 (empty after the merge): with the bat the arms stay on
// 47's last frame. Its enter does nothing (0x1019F8A0); its exit is the action behaviours'
// (0x1000E720). docs/gameplay/firearms.md 3.4.
class BehaviourArmsAim final : public BehaviourAction {
public:
    i32 id() const override { return kBehaviourArmsAim; }
    void enter(bool resumed) override { (void)resumed; }  // 0x1019F8A0
    i32 update(f32 dt, bool abort) override;              // 0x1000E7D0
};

// Behaviour 0x48 (vtable 0x1031A96C, 0xC bytes; prio 3, channels 0x11, blocked 0x10): what
// RaiseWeapon(true) starts (0x100E5870), holding the arms' channel while 30 Weapon_TakeOut plays.
// It ignores abort, so a run asked for meanwhile waits (and gets its command from it). With the
// aim held while the take-out plays it ends and its stop starts the aim (0x32, as the weapon
// switch's does: OT-1224). docs/player.md, Interactions.
class BehaviourAfterRaise final : public Behaviour {
public:
    i32 id() const override { return kBehaviourAfterRaise; }
    void enter(bool resumed) override { aimed_ = false; }  // 0x100F6D20
    i32 update(f32 dt, bool abort) override;               // 0x100FB390
    i32 stop(i32 reason) override;                         // 0x100F8F40 (no exit)

private:
    bool aimed_ = false;  // +8
};

}  // namespace Rabbids
