#pragma once

#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Behaviours/ActionBehaviours.h"

// PlayerShooting: the player's firing, reloading and hand-to-hand behaviours, one class each.
//   BehaviourShoot (slot 0x20)         a shot of the weapon in hand; also the common base of the melee swing
//   BehaviourShootRelease (0x21)       a continuous gun's release after its burst
//   BehaviourRefire (0x5F)             the chambering of a manual-action gun after a shot
//   BehaviourReload (0x22)             the reload
//   BehaviourMeleeAttack (0x3F)        the swing of the hand-to-hand weapon in hand
//   BehaviourPush (0x2B)               the push (the shove) with the boots
// Was: behaviour_shoot.h / behaviour_shoot.cpp, behaviour_shoot_release.h / .cpp, behaviour_refire.h / .cpp,
// behaviour_reload.h / .cpp, behaviour_melee_attack.h / .cpp, behaviour_push.h / .cpp.
// Specified in docs/gameplay/firearms.md (the shot 3.3, the refire 3.5, the reload 6.3, the release 8.6) and
// docs/gameplay/melee.md (the swing 3.3, the push 3.4); docs/player.md, Behaviours.

namespace Rabbids {

// A shot of the actor's weapon in hand: the player's fire-arm shot, behaviour 0x20 (vtable
// 0x1031A2AC, made by 0x100EB5A0; prio 4, channels 0x41, blocked 0x40), whose functions are the
// gamecode's common base of the melee swing (0x3F) too: its init (0x1025EBF0: the attack, the hits
// found at the press, the action, PlayAction's b2), its enter (0x1025E4C0: the actor's shot,
// vt+0x1D8, unless the weapon waits for its animation's shot signal; the action played), its
// update (0x1025E900: a hand-to-hand weapon's done once the action has played, a fire-arm's once
// the weapon's shot is over, a continuous gun's burst shot after shot until its clip is empty), its
// stop (0x1025E690: a continuous gun's loop stopped and an automatic's tail; the weapon's shot ended,
// vt+0x158; aborted, the action stopped unless the release, 0x21, runs) and its vt+0x34 (0x1025E470: the actor's vt+0x1F8, whether the next shot may
// follow). docs/gameplay/melee.md 3.3, docs/gameplay/firearms.md 3.3.
class BehaviourShoot : public Behaviour {
public:
    i32 id() const override { return kBehaviourShoot; }

    // vt+0x34 (0x1025E470 -> the actor's vt+0x1F8, 0x10255E70): no weapon in hand, or its
    // vt+0x134 (chainReady): the weapon controller's chain of a shot into the next (0x100F1A90)
    bool chainable() const;

    // 0x1025EBF0 (the hits list assigned, 0x1025E360)
    void init(i32 attack, const WeaponHits& hits, i32 action, bool b2);

    // 0x1025E4C0
    void enter(bool resumed) override;

    // 0x1025E900
    i32 update(f32 dt, bool abort) override;

    // 0x1025E690
    i32 stop(i32 reason) override;

protected:
    i32 attack_ = 0;          // +8
    WeaponHits hits_;      // +0xC
    i32 action_ = -1;         // +0x1C
    bool m_SignalAnimation_HaveShootSignal =
        false;       // +0x20: the actor's shot done (at once without m_SignalAnimation_HaveShootSignal)
    bool b2_ = false;         // +0x21
    bool continued_ = false;  // +0x22: a continuous fire's start
    i32 clip_ = 0;            // +0x24: the clip at the enter
};

// Behaviour 0x21 (vtable 0x1031A2E4, 8 bytes, made by the table's 0x1000DAA0 or the weapon
// controller's 0x100D8570; prio 5, channel 1, blocked 0x40): a continuous attack's release. The
// weapon controller starts it when the fire button is up during a continuous gun's shot
// (0x100F2A1C, once an automatic has fired two rounds of the burst); on channel 1 with a higher
// priority it aborts the shot, behaviour 0x20, whose stop leaves the arms' attack action playing
// while it runs (0x1025E690). Its enter (0x1000E6F0) ends the weapon's shot (the actor's
// 0x10256110: vt+0x158, event 9); its update (0x1000E980) is done once a reload could start (the
// actor's vt+0x1F0: the attack action over and the weapon ready) or the next shot could follow
// (vt+0x1F8); its stop is the base's (0x1000E700, its exit 0x1019F8A0: nothing). A press while it
// runs kills it and shoots (0x100F24AD). docs/gameplay/firearms.md 8.6.
class BehaviourShootRelease final : public Behaviour {
public:
    i32 id() const override { return kBehaviourShootRelease; }  // vt+0x20 (0x1000E240)
    void enter(bool resumed) override;        // 0x1000E6F0
    i32 update(f32 dt, bool abort) override;  // 0x1000E980
};

// Behaviour 0x5F (vtable 0x1031A278, 8 bytes, made by 0x100EB560; prio 4, channels 0x41, blocked
// 0x40, as the shot's): the chambering of a manual-action gun (weapon types 2, the pump shotgun,
// 0x11 and 0x12, the bolt-action rifles) after a shot whose arms' action didn't reach its signal
// list 6013, which disarms it (the weapon's +0x4B9, HumanPuppetFPS::autoRefireSignals). The aim's
// update starts it while the weapon in use is armed with a round (0x100FA8F0), and the weapon
// controller instead of the shot (0x100F1A90). Its enter replays the arms' shot action and its
// weapon puppet's 1 Shoot from their chambering part (the actor's 0x100E19E0); its update ends with
// the arms' action, or at once when the weapon may chain into its next shot. docs/gameplay/
// firearms.md 3.5.
class BehaviourRefire final : public Behaviour {
public:
    i32 id() const override { return kBehaviourRefire; }   // vt+0x20 (0x1000E220)
    void enter(bool resumed) override;         // 0x1025E4A0
    i32 update(f32 dt, bool abort) override;   // 0x1025E8A0
};

// Behaviour 0x22 (vtable 0x1031A354, 0x1C bytes, made by 0x100EB500; prio 3, channels 0x11,
// blocked 0x10): the reload. Its enter asks the actor for the reload (vt+0x1DC: the arms' 34 / 64 /
// 81 / 82 at the handling level's ratio, the weapon's state 0xE); its update ends when the actor's
// vt+0x1EC says so, tells the weapon in use to move the rounds while the arms' signal list 1010 is
// live, and cancels the reload when aborted; its stop starts the aim (mode 1: 93 ReloadToAim) when
// the aim is wanted at the end. Its exit is the action behaviours' (0x1000E720). docs/gameplay/
// firearms.md 6.3.
class BehaviourReload final : public BehaviourAction {
public:
    i32 id() const override { return kBehaviourReload; }
    void enter(bool resumed) override;      // 0x1025E480
    i32 update(f32 dt, bool abort) override;  // 0x1025E830
    i32 stop(i32 reason) override;          // 0x1025E5F0
};

// The player's melee swing, behaviour 0x3F (vtable 0x1031AB40, made by 0x100EB890; prio 3,
// channels 0x41, blocked 0xC0: it needs the aim's channel 0x40): a shot of the hand-to-hand weapon
// in hand (Rabbids/Behaviours/Player/PlayerShooting.h) whose action (40 Strike_Loose for the bat) plays at the
// weapon's strain speed for the stamina (vt+0x11C), drains the stamina (the hand-to-hand bash
// rate), turns into its "Win" follow-up (41) once a hit has counted, and voices the hit (47
// ONO_EFF_KICKBAT). docs/gameplay/melee.md 3.3.
class BehaviourMeleeAttack final : public BehaviourShoot {
public:
    i32 id() const override { return kBehaviourMeleeAttack; }

    // 0x100F8B60
    void enter(bool resumed) override;

    // 0x10105B70
    i32 update(f32 dt, bool abort) override;

private:
    u32 shotsAtEnter_ = 0;     // +0x28: the weapon's counted shots (+0x58C) at the enter
    f32 strain_ = 0;           // +0x2C: 1 − the stamina at the enter
    bool voiceAllowed_ = true; // +0x30
};

// The player's push (the shove), behaviour 0x2B (vtable 0x1031A7CC, made by 0x100EB6F0; prio 4,
// channels 0x11, blocked 0x90): 46 Weapon_Pickaxe_Push (212 in a crouch area) played; once its
// signal list 1001 is live, the front kick's weapon (the boots, PA+0xE18) shoots its push attack
// (attack 1: the zone's capsule, Rabbids/Weapons/Weapon_Entity/Weapon_Entity_HandToHand.h); the voice 46
// ONO_EFF_PUSHBACK when it reached an entity; done once the action has played. Every frame: the
// action's speed by the push curve and the strain, the controller's move and turn factors
// (hthCoefFromTime_Move / _Rotate) and the push-back stamina drain. docs/gameplay/melee.md 3.4.
class BehaviourPush final : public Behaviour {
public:
    i32 id() const override { return kBehaviourPush; }

    // 0x10105F80: the hits found at the press (+0x1C list)
    void init(const WeaponHits& hits) { hits_ = hits; }
#ifdef ZD_VR
    // The player's own hands push: the hit does not wait for the hidden arms' (docs/after-finishing/vr.md)
    void handsPushSet() { handsPush_ = true; }
#endif

    // 0x100F7B50
    void enter(bool resumed) override;

    // 0x101001D0
    i32 update(f32 dt, bool abort) override;

    // 0x100F97A0 (the stop is the base's 0x1000E700)
    void exit(bool aborted) override;

private:
    // The states of state_
    enum State : i32 {
        kBootsArmed = 0,  // waiting until the boots' shot isn't running
        kPushing = 1,     // the push's shot, then its voice
        kPushEnded = 2,   // the action plays out
        kResumed = 3,     // entered resumed: done at once
    };

    static constexpr i32 kPushAction = 0x2E;  // 46 Weapon_Pickaxe_Push (212 in a crouch area)

    i32 state_ = 0;            // +8: 0 the boots armed, 1 the push, 2 its end, 3 resumed
    f32 time_ = 0;             // +0xC
    i32 action_ = kPushAction; // +0x10
    f32 strain_ = 0;           // +0x14
    bool voiceAllowed_ = true; // +0x18
    WeaponHits hits_;       // +0x1C
#ifdef ZD_VR
    bool handsPush_ = false;
#endif
    bool shot_ = false;        // +0x2C: the push's shot made
};

}  // namespace Rabbids
