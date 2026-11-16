#pragma once

#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Behaviours/ActionBehaviours.h"

// The zombies' behaviours that play an action or a generic action on the puppet.
//   BehaviourPlayAction     no slot: the base that plays an action or a generic action and ends when it has ended
//   BehaviourGenericAction  slots 0, 6, 0x14, 0x40, 0x41, 0x51 (the id is the constructor's argument): a generic action
//                           with a move command submitted every frame, for a duration or until it ends
//   BehaviourPlayGeneric    slot 0x3E: a generic action played once (the grab-bite's, the finishing blow's reaction)
//   BehaviourDelayedAction  slot 0x24: an action played after a delay (the zombie's start)
//   BehaviourWaitUpright    slot 0x31: the generic action that waits for the body to stand up
//   BehaviourFall           slot 0x15: the airborne category, the actor's sight flattened while it falls
// Was: behaviour_play_action.h / behaviour_play_action.cpp, behaviour_generic_action.h / behaviour_generic_action.cpp,
// behaviour_play_generic.h, behaviour_delayed_action.h / behaviour_delayed_action.cpp,
// behaviour_wait_upright.h / behaviour_wait_upright.cpp, behaviour_fall.h / behaviour_fall.cpp.
// Docs: docs/gameplay/zombies.md 4.3, 4.4; docs/gameplay/melee.md 5.3, 6.

namespace Rabbids {

class Puppet;

// The behaviours that play an action or a generic action on the actor's puppet (0x1C bytes: +8
// the action, +0xC the kit action it played, +0x10 the generic action, +0x14 a sound item, +0x18 /
// +0x19 PlayAction's two flags; ours: the class's name isn't known): the base of the zombies'
// generic action behaviours (Rabbids/Behaviours/Zombies/ZombieActions.h) and of the start's delayed action
// (Rabbids/Behaviours/Zombies/ZombieActions.h). Its enter plays (0x1000E600) and its update ends once
// what it plays has ended (0x1000E770). docs/gameplay/zombies.md 4.3.
class BehaviourPlayAction : public Behaviour {
public:
    // 0x1000E600: an action (+8) after a StopAction of the puppet's (0x1025BFC0, vt+0x12C) and
    // played (0x1025BF60: vt+0x128 with the flags), its kit action kept (+0xC); else a generic action
    // (+0x10) the same way (0x1000EC20 -> 0x1025BF90: vt+0x140); then the sound item (+0x14) on the
    // puppet's own list (0x10274E90)
    void enter(bool resumed) override;

    // 0x1000E770: 3 when aborted; 1 once the generic action (without an action) or the action
    // (without a generic one) has ended (0x1025BEA0, 0x1025BE80); else 0
    i32 update(f32 dt, bool abort) override;

protected:
    Puppet* puppet() const;

    // 0x1000EBC0: the action set and played now, its kit action kept
    void actionPlay(i32 action, bool b1, bool b2);

    // 0x1025BEA0: the puppet's generic action `generic` is done (0x102734D0); true without a puppet
    bool genericEnded(i32 generic) const;

    // 0x1025BE80: the puppet's action `action` isn't playing (0x10273350); true without a puppet
    bool actionEnded(i32 action) const;

    i32 action_ = -1;      // +8
    i32 kitAction_ = -1;   // +0xC
    i32 generic_ = -1;     // +0x10
    i32 soundItem_ = -1;   // +0x14
    bool b1_ = false;      // +0x18
    bool b2_ = false;      // +0x19
};

// The zombies' generic action behaviour (constructor 0x10263580, 0xF4 bytes; base rabbids/
// Behaviours/Zombies/ZombieActions.h): a generic action played with a move command submitted every frame,
// for a duration or until the generic action ends. One class under several vtables, one per table
// id: 0 (0x1034657C: the idle, the waits), 0x14 (0x103242D8: the detection reactions), 6
// (0x10324340), 0x51 (0x103242A4), 0x40 / 0x41 (0x103246C0 / 0x103246F4: the wolf trap's). Its
// fields: +0x1C the duration, +0x20 the time left, +0x24 the mode (4: the idle's generic 0x10000 by
// the puppet's speed category), +0x28 "until the generic action ends", +0x2C the command.
// docs/gameplay/zombies.md 4.3.
class BehaviourGenericAction : public BehaviourPlayAction {
public:
    explicit BehaviourGenericAction(i32 id) : id_(id) {}
    i32 id() const override { return id_; }

    // 0x10263860(generic, sound item, command, b1, b2, duration): no action (+8 = −1); the
    // command copied (0x10259F00, 0x10259C50)
    void configure(i32 generic, i32 soundItem, const EntityCommand& command, bool b1, bool b2, f32 duration);

    // +0x24: 4 turns the generic action 0x10000 into the puppet's speed category's (0x10263630)
    void modeSet(i32 mode) { mode_ = mode; }

    // 0x10263630: the generic 0x10000 by the mode (4: the puppet's speed category, +0x944) into
    // 0x10000 / 0x10001 / 0x10002; the play (0x1000E600); not resumed: the time left = the duration,
    // +0x28 = (duration == 0) unless there's neither an action nor a generic one
    void enter(bool resumed) override;

    // 0x102636F0: the time counted down; aborted 3; with an action or a generic one, 1 once it has
    // ended; else the command submitted (0x1025B880) and 1 once the time is out (unless +0x28)
    i32 update(f32 dt, bool abort) override;

    // The mode (+0x24) that picks the idle's generic action by the puppet's speed category (0x10263630)
    static constexpr i32 kModeBySpeedCategory = 4;

protected:
    i32 id_;
    f32 duration_ = 0;                    // +0x1C
    f32 timer_ = 0;                       // +0x20
    i32 mode_ = kModeBySpeedCategory;     // +0x24
    bool untilEnd_ = true;                // +0x28
    EntityCommand command_;               // +0x2C
};

// Behaviour 0x3E of the zombies' table (vtable 0x103241CC, 0x1C bytes, factory 0x10090EF0, also
// the default of 0x10092E90; prio 5, channels 0, blocked 2): the play-action base itself (enter
// 0x1000E600, update 0x1000E770, exit 0x1000E720) with a generic action, done once it has played.
// The grab-bite starts it on the zombie over the player it killed (docs/gameplay/zombies.md 4.4),
// the finishing blow's use for the zombie's own reaction (0x10099080, docs/gameplay/melee.md 6).
class BehaviourPlayGeneric final : public BehaviourPlayAction {
public:
    i32 id() const override { return kBehaviourPlayGeneric; }  // 0x10091420

    // 0x10091DB0(generic, b1, b2, sound item)
    void configure(i32 generic, bool b1, bool b2, i32 soundItem) {
        generic_ = generic;
        b1_ = b1;
        b2_ = b2;
        soundItem_ = soundItem;
    }

    // (exit 0x1000E720: with b2, as the grab and the finishing blow set it, nothing)
};

// Behaviour 0x24 of the zombies' table (vtable 0x10324234, 0x24 bytes; prio 2, channels 0, blocked
// 0xB7; base Rabbids/Behaviours/Zombies/ZombieActions.h): an action played after a delay (+0x1C the time
// left, +0x20 started). The zombie's start starts it directly (BunnyActor vt+0x208, 0x10095C00:
// action 0x4C when the actor's +0x2EC is 1, else none, no delay), which blocks every other
// behaviour's channels until it ends. docs/gameplay/zombies.md 4.3.
class BehaviourDelayedAction final : public BehaviourPlayAction {
public:
    i32 id() const override { return kBehaviourDelayedAction; }

    // 0x10091DE0: the action and the delay; started at once without one
    void configure(i32 action, f32 delay);

    // 0x10091710: the play (0x1000E600) with no action until started
    void enter(bool resumed) override;

    // 0x10091C10: the delay counted down; aborted 3; not started: the action played once the delay
    // is out (0x1000EBC0); started: the base's (0x1000E770)
    i32 update(f32 dt, bool abort) override;

private:
    f32 delay_ = 0;         // +0x1C
    bool started_ = false;  // +0x20
};

// Behaviour 0x31 of the zombies' table, the wait until upright (the generic action class with its
// own enter: vtable 0x1032430C, factory 0x10090FC0, constructor 0x10263580; prio 2, channels 0x15,
// blocked 0x10): the brain's state 0x10 starts it with the generic 0x10000 (0x100B6E10), which its
// enter turns into the get-up of the lying pose the body's ragdoll gives (0x100CEF30: the lying
// category, generic 0, or 1 crawling), before the generic action's enter; then the body laid down
// (category 2) with its ragdoll flags cleared. The get-up actions' list 1007 signals stand it up;
// it ends with the action. docs/gameplay/zombies.md 4.4; docs/gameplay/melee.md 5.3.
class BehaviourWaitUpright final : public BehaviourGenericAction {
public:
    BehaviourWaitUpright() : BehaviourGenericAction(kBehaviourWaitUpright) {}

    // 0x10263520
    void enter(bool resumed) override;
};

// Behaviour 0x15 of the zombies' table, the fall (vtable 0x103244E0; factory 0x10090E80): the puppet's airborne
// category while the actor falls, and the actor's sight flattened onto the horizontal plane every frame (it rights a
// tumbling pose). Its action (+8) is set to kFallAction, but enter does not play it (0x10091670).
class BehaviourFall : public BehaviourAction {
public:
    // The action the fall carries (+8, set by the constructor)
    static constexpr i32 kFallAction = 0x3A;

    BehaviourFall() { action_ = kFallAction; }
    i32 id() const override { return kBehaviourFall; }

    // 0x10091670
    void enter(bool resumed) override;

    // 0x100917D0
    i32 update(f32 dt, bool abort) override;
};

}  // namespace Rabbids
