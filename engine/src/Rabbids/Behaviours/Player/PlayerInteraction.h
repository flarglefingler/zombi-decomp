#pragma once

#include <memory>

#include "Gear/Math/Math.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Abi/Handles.h"

// PlayerInteraction: the player's behaviours that use things: interactive templates (doors, loot containers, crouch
// areas, the corpse extraction), the backpack's search, the scanner and a scripted action.
//   BehaviourInteraction       (0x34)  the use of an interactive template: walk in, the template's generic action
//   BehaviourInteraction35     (0x35)  the same for a template whose use ends the interaction (a door's callback)
//   BehaviourExtractVirucide   (0x56)  the corpse extraction (the eye or the serum): the interaction plus the
//                                      mashing application
//   BehaviourBackpack          (0x43)  the backpack's search while the inventory application is shown
//   BehaviourScanner           (0x47)  the scanner's pad raised while its key is held
//   BehaviourPlayerAction      (0x23)  a scripted action on the player's puppet (Exec_StartPlayerAction)
// Was: behaviour_interaction.h / behaviour_interaction.cpp (the first three classes), behaviour_backpack.h /
//      behaviour_backpack.cpp, behaviour_scanner.h / behaviour_scanner.cpp, behaviour_player_action.h /
//      behaviour_player_action.cpp.
// Specified in docs/player.md (Behaviours, Interactions), docs/gameplay/loot.md 4, docs/gpe/doors.md 7.2,
// docs/gameplay/inventory.md 9.3, docs/gameplay/scanner.md 3 and docs/gameplay/flow/death.md 3.
namespace Rabbids {

class DRCManager;
class HumanPuppet;
class InteractiveTemplate;
class PlayableActor;
class Puppet;

// Behaviour 0x34 (vtable 0x1031AB78, 0x60 bytes, made by 0x100D8980; prio 5, channels 0x13,
// blocked 0x32): the interaction a template's use starts (0x100E0190, the default case: the crouch
// areas' type 2). Its first update uses the template (a crouch area marks the actor in it) and asks
// for the template's generic action; it ends when that action has played (at once for none). A
// template with the third-person view (+0x34: the loot containers) lowers the weapon and asks the
// camera's third person by its camera fields, so the third-person puppet plays the action (the
// loot's loops until the close); the walk-in's teleport places the actor at the reach point.
// docs/player.md, Interactions; docs/gameplay/loot.md 4.
class BehaviourInteraction : public Behaviour {
public:
    explicit BehaviourInteraction(InteractiveTemplate* interactiveTemplate = nullptr);
    i32 id() const override { return kBehaviourInteraction; }

    // 0x100E27C0: the template (+0x10) and its object's reference (+0xC)
    void templateSet(InteractiveTemplate* interactiveTemplate);
    void enter(bool resumed) override;        // 0x100F8520
    i32 update(f32 dt, bool abort) override;  // 0x101049C0
    void exit(bool aborted) override;         // 0x100FA480

protected:
    InteractiveTemplate* interactionTemplate() const { return templateLife_.expired() ? nullptr : template_; }

    // The walk-in's m_Reach_Teleport branches, which the corpse extraction's own update (0x100FE650) does differently:
    // at the template's point (no waypoint), the actor placed at the frame's point at once, `cut` whether the final
    // placement is still a cut; and at a waypoint's frame
    virtual void reachTeleportAtPoint(Gear::Mat4& frame, bool& cut);
    virtual void reachTeleportAtWaypoint(const Gear::Mat4& frame);

private:
    // The values of state_
    static constexpr i32 kStateWalkIn = 0;  // walking (or placed) to the interaction's point
    static constexpr i32 kStateAction = 1;  // the template's use began, its generic action plays
    static constexpr i32 kStateDone = 2;    // the action has played

    // Where the walk-in takes the actor (0x101049C0's local_7c..local_4c, local_8c and local_5)
    struct WalkInTarget {
        Gear::Mat4 frame;    // the side, the sight, the up and the position
        bool cut = true;     // the final placement is a cut unless the teleport placed the actor
        bool exact = false;  // the sight is to be faced exactly (the orientation was slerped)
    };

    void viewMode(bool on);  // 0x100F6450

    // 0x100F8520's part for a template with the third-person view (+0x34): the camera's request
    void thirdPersonEnter();

    // 0x101049C0's walk-in (state 0 while the time left is above 0): walks to the interaction's
    // point or waypoint, or is placed there at once with m_Reach_Teleport; true once it stands there.
    // It is made of the steps below, run in this order
    bool walkIn(f32 dt);

    // Step 1 of the walk-in, no waypoint or a template that doesn't ask for the position: the
    // template's point less its height, facing against its direction; the teleport places the actor
    void walkInTargetAtPoint(WalkInTarget& target, HumanPuppet* puppet);

    // Step 1 of the walk-in, a waypoint with the position: the waypoint's frame, the actor placed
    // on it with the teleport, else with m_Reach_Orientation its rotation slerped
    void walkInTargetAtWaypoint(WalkInTarget& target, OBJ* waypoint, HumanPuppet* puppet);

    // Step 2: the look, toward the template's point from the eye, at most pi rad/s about the object's X
    Gear::Vec3 walkInLook(f32 dt, HumanPuppet* puppet);

    // Step 3: the actor's command (to the point, the sight, the look); returns the share of the
    // maximum speed it arrives at
    f32 walkInCommand(const Gear::Vec3& pos, const Gear::Vec3& sight, const Gear::Vec3& up, bool exact,
                      const Gear::Vec3& look);

    // Step 4: the actor stands at the point (or past it along the way in)
    bool walkInArrived(const Gear::Vec3& pos, const Gear::Vec3& sight, const Gear::Vec3& up, f32 arrivalRatio);

    // Step 5: the puppet placed at the actor and the sight set when it is more than a degree off
    void walkInPlace(HumanPuppet* puppet, const Gear::Vec3& sight, const Gear::Vec3& up, bool cut);

    // The walk-in's teleport branch: the sweeps and the placement at the frame's point
    void teleport(Gear::Mat4& frame);

    i32 state_ = 0;                          // +8: 0 the walk-in, 1 the action, 2 done
    f32 waitTrace_ = 0;                      // (ZD_LOOT_TRACE: the time since the wait's last line)
    std::weak_ptr<const char> templateLife_;
    InteractiveTemplate* template_ = nullptr;  // +0x10 (+0xC its object)
    i32 generic_ = -1;                       // +0x14: the generic action asked for
    bool viewMode_ = false;                  // +0x18: the view mode 2 set (signal list 1009)
    f32 timer_ = 0;                          // +0x1C: the walk-in's time left
    Gear::Mat4 start_;                       // +0x20: the puppet's matrix at the start
};

// Behaviour 0x35 (vtable 0x1031ABAC, made by 0x100D89E0; prio 5, channels 0x01, blocked 0x00): the
// same enter, update and exit as 0x34, for a template whose use ends the interaction (vt+0xE8: a
// door's callback). It blocks none of the walk's channels, so the controller keeps exploring.
// docs/gpe/doors.md 7.2.
class BehaviourInteraction35 final : public BehaviourInteraction {
public:
    explicit BehaviourInteraction35(InteractiveTemplate* interactiveTemplate = nullptr)
        : BehaviourInteraction(interactiveTemplate) {}
    i32 id() const override { return kBehaviourInteraction35; }
};

// 0x56, vtable 0x1031ACB8: the corpse extraction's walk-in and changing generic actions: the
// interaction of 0x34, whose enter also opens the DRC manager's mashing application (mode 2 for
// the eye, 3 for the serum; docs/gameplay/zombie_types.md) and whose exit closes it when aborted.
class BehaviourExtractVirucide final : public BehaviourInteraction {
public:
    explicit BehaviourExtractVirucide(InteractiveTemplate* interactiveTemplate = nullptr, bool doctor = false)
        : BehaviourInteraction(interactiveTemplate), doctor_(doctor) {}
    i32 id() const override { return kBehaviourExtractVirucide; }
    void enter(bool resumed) override;  // 0x100F7460
    void exit(bool aborted) override;   // 0x100F94D0

protected:
    // 0x100FE650: the update of 0x56 is its own copy of 0x101049C0's, whose reach teleport places the actor at once with
    // no sweeps: 0x1025C8C0(point, sight, up, not still, ...) with the aim orientation not reset and a cut at the
    // template's point (the cut then cleared), a waypoint's the aim orientation reset (0x1025C8C0(.., 0, 0, 1, 1))
    void reachTeleportAtPoint(Gear::Mat4& frame, bool& cut) override;
    void reachTeleportAtWaypoint(const Gear::Mat4& frame) override;

private:
    bool doctor_;
};

// Behaviour 0x43 (vtable 0x1031A55C, 0x14 bytes; prio 4, channels 0x31, blocked 0x32): the
// backpack's search, which the DRC manager's switch starts directly when it turns the inventory
// application on (0x102AC4F0). The weapon put away, the camera to its custom third person (mode 5
// on the actor's object), the puppet's BackPack_Search_Start (330), BackPack_Search (331) while the
// inventory is shown (0x102ABDD0), BackPack_Search_End (332) once it isn't, the camera back; the
// bag (the actor's puppet's backpack object, linked to its bone 0x9BD6CFAB) shown while a
// third-person puppet exists: the custom camera's third person makes the actor's puppet the third
// person's (docs/player.md, The swap). docs/gameplay/inventory.md 9.3.
class BehaviourBackpack final : public Behaviour {
public:
    i32 id() const override { return kBehaviourBackpack; }

    // 0x100F6CC0: the weapon lowered (0x100E5A40(1)); the bag's reference (+0xC) let go, its link
    // (+0x10) none, the state (+8) 0
    void enter(bool resumed) override;

    // 0x100FADD0 (docs/gameplay/inventory.md 9.3): failed without the DRC manager; aborted, the
    // manager's current application none when of group 1 (0x102AAB50), and 3 returned
    i32 update(f32 dt, bool abort) override;

    // 0x100F8E00: the bag hidden and unlinked; aborted, the manager's close (0x102ACC00); the
    // weapon raised (0x100E5870(1)); the camera's first person (0x101935F0(1)); not aborted, the
    // puppet looks along its object's sight (vt+0x108)
    void exit(bool aborted) override;

    // 0x10105E30: the DRC manager's start (0x102AC4F0) while it runs: in its closing states (3 and 4)
    // the search begins again (state 0)
    void restart() {
        if (state_ == kStateSearchEnd || state_ == kStateClosing) state_ = kStateWaitLowered;
    }

private:
    // The values of state_
    static constexpr i32 kStateWaitLowered = 0;  // waiting for the weapon down, then the camera and 330 start
    static constexpr i32 kStateSearchStart = 1;  // 330 plays, the bag shown; 331 once it has played
    static constexpr i32 kStateSearch = 2;       // 331 plays while the inventory is shown
    static constexpr i32 kStateSearchEnd = 3;    // 332 plays; the bag let go past 0.7 of it
    static constexpr i32 kStateClosing = 4;      // waiting for the camera's blend, then done

    i32 state_ = 0;            // +8
#ifdef ZD_VR
    bool onPad_ = false;  // on the pad in the player's own hand: no kneel, the view stays the player's
#endif

    // The bag hidden, unlinked and let go (0x100FADD0's state 3, 0x100F8E00)
    void bagRelease(PlayableActor& actor);
    OBJ* bag_ = nullptr;    // +0xC: the bag's reference
    i32 bagLink_ = -1;         // +0x10: its link to the third-person puppet's bone
};

// 0x102A9C40: the actor's table's 0x43 when it has a factory (the player's hasn't), else this class
std::unique_ptr<Behaviour> behaviourBackpackMake();

// Behaviour 0x47 (vtable 0x1031AA3C, 0x24 bytes, factory 0x1000E020 in 0x1000CF80's table: prio 4,
// channels 0x31, blocked 0x32): the scanner, which the controller starts while the scanner's key
// (action 24, C) is held (0x100F33D9..0x100F3507, 0x100EB7D0). The weapon put away, the pad raised
// (350 Scanner_TakeOut, 351 Scanner_Loop, the turns 354..357) with the DRC manager's scanner open
// (0x102ACAF0) while the key stays held; its release lowers it (352's wait, 0.3 s) and the exit
// closes the scanner (0x102ACDC0). docs/gameplay/scanner.md 3.
class BehaviourScanner final : public Behaviour {
public:
    i32 id() const override { return kBehaviourScanner; }  // vt+0x20 (0x1000E420)

    // vt+0x10 (0x100F8050)
    void enter(bool resumed) override;

    // vt+0x14 (0x10102830)
    i32 update(f32 dt, bool abort) override;

    // vt+0x1C (0x100F9FB0)
    void exit(bool aborted) override;

    // 0x100E2350: the scanner's key held: (action 1 held with the players list's +0x106F: [I] the flag
    // clear, no exit) the puppet on the ground (the actor's vt+0xCC), the game manager's stick
    // (0x10288D60: [I] true), and action 24 held in the controller's set 0 (its mask's 0x1000000)
    static bool keyHeld(const PlayableActor& actor);

private:
    // The values of state_
    static constexpr i32 kStateWaitingForWeapon = 0;  // waiting for the weapon down
    static constexpr i32 kStateRaised = 1;            // the pad is raised (350, 351, the turns)
    static constexpr i32 kStateReleased = 2;          // the key let go, the 0.3 s window to hold it again
    static constexpr i32 kStateLowered = 3;           // the pad is down

    // The scanner's model taken off the third-person puppet's bone (0x102722D0 on the puppet of +0x10,
    // when it's still there) and hidden (vt+0x74(0))
    void modelUnlink();

    // The steps of 0x10102830's update, one per state (the arms of its switch), run by update():
    // state 0: the scanner opened and 350 played, or done when released with the camera settled
    i32 updateWaitingForWeapon(PlayableActor& actor, HumanPuppet* puppet, DRCManager* drc, bool cameraSettled);

    // state 1: the model linked, the turns and the loop, the command; released: state 2
    void updateRaised(PlayableActor& actor, HumanPuppet* puppet, bool cameraSettled);

    // state 2: the key again within 0.3 s goes back to 350 (state 1), else the camera's first person (state 3)
    void updateReleased(PlayableActor& actor, HumanPuppet* puppet, f32 dt);

    // state 3: the model unlinked, the body turned to the scanner's horizontal sight; done
    i32 updateLowered(PlayableActor& actor);

    // State 1's first step: once, with the third-person puppet, the scanner's model linked to its bone
    void modelLink(HumanPuppet* puppet);

    // State 1's turns toward the scanner's sight, while the key stays held: the loop's blend or the
    // turns 354..357
    void raisedTurns(HumanPuppet* puppet, const Gear::Vec3& sight);

    // The loop's tree variables of the first-person puppet leaning to the side the sight is on
    void loopLean(Puppet& firstPerson, f32 angle);

    i32 state_ = 0;               // +8: 0 waiting for the weapon down, 1 raised, 2 released, 3 lowered
    i32 link_ = -1;               // +0xC: the scanner model's link to the third-person puppet's bone
    OBJRef* linked_ = nullptr; // +0x10: that model's reference
    Gear::Vec3 aim_;              // +0x14: the scanner's sight (the application's +0x1FC, 0x101D7F00)
    f32 timer_ = 0;               // +0x20
};

// 0x100EB7D0: the actor's table's 0x47 when it has a factory, else this class
std::unique_ptr<Behaviour> behaviourScannerMake();

// Behaviour 0x23 (vtable 0x1031A89C, 0xC bytes; factory 0x1000E040; prio 5, channels 0x10,
// blocked 0x10): a scripted action on the player's puppet, which Exec_StartPlayerAction
// (0x1001BD30 -> 0x10022D20 -> 0x100242E0) starts with its m_ActionId at +8. The rebirth and
// first-survival wake events ask for action 500, the first-person get-up from the Safe House bed
// (docs/gameplay/flow/death.md 3).
class BehaviourPlayerAction final : public Behaviour {
public:
    explicit BehaviourPlayerAction(i32 action = 0) : action_(action) {}
    i32 id() const override { return kBehaviourPlayerAction; }      // 0x100ADA50
    void enter(bool resumed) override;            // 0x100F8170
    i32 update(f32 dt, bool abort) override;      // 0x10103090
    void exit(bool aborted) override;             // 0x100FA1C0 (stop: the base 0x1000E700)
    i32 action() const { return action_; }

private:
    i32 action_ = 0;  // +8
};

}  // namespace Rabbids
