#pragma once

#include <vector>

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// The puppets' actions (rabbids::Puppet, the base of HumanPuppetFPS; constructor 0x102708B0;
// docs/formats/animation.md 5): the action node the puppet plays on its object's action kit, the
// action it wants (PlayAction), the per-frame request that sets it on the node, and the variables
// the first-person puppet weighs the action's tree with (0x1007A8A0). All through the ACT_*
// natives of the AI function table.
namespace Rabbids {

class GenericActionMap;

// What 0x1007A8A0 weighs the tree of the current action with.
struct PuppetAnimationInputs {
    f32 speed = 0;  // puppet +0x264: the speed the steering measured (+0x500, copied in the after-apply)
    f32 maxSpeed = 0;  // vt+0xA4 (0x1027E370): the steering's maximum for the gait
    f32 stamina = 1;  // the actor's +0xC34 (actor vt+0xAC -> vt+0x12C -> +0xC34)
    MathCurve* restCurve = nullptr;  // +0x688, m_Animation_StaminaBlendFilter_Resting
    MathCurve* runCurve = nullptr;  // +0x680, m_Animation_StaminaBlendFilter_Running
    f32 crouchSpeedFactor = 0.5f;  // the actor's +0x8E4, m_Crouch_SpeedFactor (211's weights)
};

class PuppetActions {
public:
    // An end callback (+0x208 its object, +0x210 its function), called once with the action and
    // why it ended (0x10272DA0): 0 finished, or missing from the kit; 1 stopped; 2 another action
    // was asked for. Setting one (0x1025BC10) replaces the last.
    using EndCallback = void (*)(void* context, i32 action, i32 reason);

    // The puppet kind's generic-action map (vt+0x144), given the kit to fill it with.
    using GenericMapGet = GenericActionMap* (*)(MDF* kit);

    // Puppet init's part (0x10275DC0): the object's action kit (+0xE4, OBJ_MDFGet class 15), the
    // generic-action map (vt+0x144, +0x218), the tree (vt+0x114 = 0x10271DE0: ACT_TreeClear, and
    // one action node at the root, +0x110), made the component's current action node
    // (ACT_CurActionNodeSet), and StopAction of +0xE8.
    // `firstAction`: the action the tree's node plays from the start (rabbids::BunnyPuppet's
    // vt+0x114, 0x100864C0: ACT_NodeActionSet(0) after the node; −1 none, the first-person puppet's
    // 0x10271DE0)
    void init(OBJ* object, GenericMapGet genericMap, i32 firstAction = -1);

    // Puppet::PlayAction (0x10273710): the action (+0xE8), the kit action it resolves to (+0xEC,
    // vt+0x148: a random pick among its variations), a new request (+0xF4), speed 1, the set flags
    // (+0x104); the previous action's end callback gets reason 2.
    void play(i32 action, bool followsCommand, bool flagsOutlast, i32 flags);

    // Puppet::StopAction (0x10273800): when it's the current action, its end callback (reason 1)
    // and no action.
    void stop(i32 action);

    // 0x1025BC10's part: the end callback of the action asked for.
    void endCallbackSet(void* context, EndCallback callback);

    // 0x1025BCA0: the end callback forgotten, not called.
    void endCallbackClear() {
        endContext_ = nullptr;
        endCallback_ = nullptr;
    }

    // vt+0x130 (0x10072300 -> 0x10273580): no action, its end callback forgotten (not called).
    void cancel() {
        action_ = kitAction_ = -1;
        endCallbackClear();
        flagsOutlast_ = false;
        timer_ = -1.0f;
    }

    // 0x102735D0: the play speed (+0xFC) when `action` is the wanted one.
    void speedSet(i32 action, f32 speed) {
        if (action_ == action) speed_ = speed;
    }

    // 0x102735F0: the play speed (+0xFC) when `generic` is the generic action asked for (+0x21C)
    void genericSpeedSet(i32 generic, f32 speed) {
        if (generic_ == generic) speed_ = speed;
    }

    f32 speed() const { return speed_; }  // +0xFC

    // 0x10273610: a ratio for the node to take at the next request (+0x100)
    void ratioSet(f32 ratio) { ratio_ = ratio; }

    // 0x10272E80's part, after the play: the old node's ratio (ACT_NodeRatioGet on its kit and node;
    // 0 while its request is pending, +0xF4), its end callback (+0x208, +0x210..+0x214) and its
    // generic action asked for (+0x21C)
    void takeOver(const PuppetActions& old);

    // (0x10273850's part) the generic action asked for forgotten (+0x21C = -1)
    void genericForget() { generic_ = -1; }

    // vt+0x148 (0x10076290 -> 0x10272CB0): the kit action `action` resolves to (a random pick among
    // its variations, which steps the gamecode's random numbers)
    i32 resolve(i32 action) const { return pick(action); }

    // --- PlayGenericAction (0x10273790), with the puppet's PlayAction (vt+0x128) between ---
    // Its first part: with a map (+0x218), the kit action of `generic` for the category (+0xEC,
    // the map's pick kept at +0xF0) and no variation pick for the PlayAction that follows (+0x108
    // = 0); the action, −1 for none. False without a map (nothing is played).
    bool genericBegin(u32 generic, i32 category, const std::vector<i32>& parents, i32* action);

    // Its end: the generic action asked for (+0x21C) and the variation pick back on.
    void genericEnd(i32 generic) {
        generic_ = generic;
        variationPick_ = true;
    }

    // 0x102734D0: `generic` isn't the generic action asked for any more (+0x21C), or the wanted
    // action isn't playing (notPlaying).
    bool genericDone(i32 generic) const { return generic_ != generic || notPlaying(action_); }

    // 0x10273500: a PlayAction of `action` waits for the next request (+0xF4) and resolves to the
    // kit action asked for (+0xEC; vt+0x148, which steps the gamecode's random numbers when the
    // action has variations to pick from).
    bool pending(i32 action) const { return requested_ && pick(action) == kitAction_; }

    // 0x10273260: the node's ratio (ACT_NodeRatioGet); with an action other than −1, 0 unless the
    // node plays what it resolves to (vt+0x148).
    f32 nodeRatio(i32 action) const;

    // vt+0x11C (0x10271FE0): the node's magic-box move this frame (ACT_CurMBMoveGet into +0x118)
    // while it plays an action it hasn't finished; else +0x118 kept with +0xF6, zeroed without;
    // returned through the object's axes (OBJ_VecLocalToGlobal).
    Gear::Vec3 mbMove(OBJ* object);

    // +0x124: the magic box's end in the world's axes, as the last action set left it (the zombie's
    // anti-penetration reads it as the direction the body is going)
    Gear::Vec3 mbFinal() const { return mbFinal_; }

    // vt+0x134 (0x10273880, from 0x102751A0): the action on the node when it isn't the one wanted
    // (ACT_NodeActionSet, and the magic box's end ACT_MBFinalPosGet), its speed
    // (ACT_NodeActionSpeedSet), a pending ratio (ACT_NodeRatioSet); the end callback when the
    // node's action finished or the wanted one isn't in the kit.
    void request(f32 dt, OBJ* object);

    // 0x1007A8A0's end (HumanPuppetFPS vt+0x78): the current action's weights as variables 0, 1,
    // 2... of its item 0's tree, each at least 0.01 (docs/formats/animation.md 5.3).
    void variablesSet(const PuppetAnimationInputs& inputs);

    // vt+0x118 (0x10271EC0): the custom flags (u16_CustomFlags) of the kit action's item the node
    // plays (item 0 when the node plays another action), 0 when there's no such action, it has no
    // item, or the node finished it (unless +0xF6).
    u32 customFlags() const;

    // The first-person puppet's idle variation (+0x830 / +0x82C; its vt+0x148, 0x10076290, and
    // 0x1007A8A0 read them): while the action asked for is `base`, the armed variation stands in for it.
    // The setting bit 0x1000 that turns this off ([DAT_10379E8C+0x10CC]+0x84, T15 (4)) is taken as off
    void variationEnable() { variationEnabled_ = true; }
    void variationSet(i32 base, i32 armed) {
        variationBase_ = base;
        variationArmed_ = armed;
    }

    i32 variationBase() const { return variationBase_; }  // +0x830
    i32 variationArmed() const { return variationArmed_; }  // +0x82C

    // 0x10273350 (ours: its name isn't known): false while `action` is the wanted one (+0xE8) and
    // its kit action (+0xEC) is valid, unless the node plays the kit action and finished it with no
    // new request; true otherwise (another action, none, no kit, an invalid kit action).
    bool notPlaying(i32 action) const;

    i32 action() const { return action_; }  // +0xE8
    i32 kitAction() const { return kitAction_; }  // +0xEC
    // Ours (co-op, docs/after-finishing/coop.md 12.68): the plays so far (a guest's copy of the host's zombie plays again when the
    // host's did, the same action too), and the clip a play picked set to the host's (pick is random on each machine)
    u8 plays() const { return plays_; }
    void kitActionSet(i32 kitAction) { kitAction_ = kitAction; }
    i32 flags() const { return flags_; }  // +0x104: ACT_NodeActionSet's flags
    i32 generic() const { return generic_; }  // +0x21C
    f32 timer() const { return timer_; }  // +0xF8

    // The two flags PlayAction took (the DLL's b1 and b2, which the callers keep calling so)
    bool b1() const { return followsCommand_; }  // +0xF5: the steering keeps following the command (0x10272BF0)
    bool b2() const { return flagsOutlast_; }  // +0xF6: the action's custom flags (and magic box) outlast its end

    // The action's random stop timer: a list-1003 signal beginning sets it (0x10271420 stores
    // the signal's length times the shared random table's next entry), and the request counts it
    // down to a stop of the action (0x10273880)
    void timerSet(f32 seconds) { timer_ = seconds; }

    GenericActionMap* genericMap() const { return genericMap_; }  // +0x218
    void genericMapSet(GenericActionMap* map) { genericMap_ = map; }
    MDF* kit() const { return kit_; }  // +0xE4
    i64 node() const { return node_; }  // +0x110

private:
    i32 pick(i32 action) const;  // vt+0x148 (0x10076290 -> 0x10272CB0)
    void end(i32 action, i32 reason);  // 0x10272DA0

    MDF* kit_ = nullptr;  // +0xE4
    i32 action_ = -1;  // +0xE8
    i32 kitAction_ = -1;  // +0xEC
    bool requested_ = false;  // +0xF4: a PlayAction to set on the node
    bool followsCommand_ = false;  // +0xF5 (read by the behaviours' command test, 0x10272BF0)
    bool flagsOutlast_ = false;  // +0xF6
    f32 timer_ = -1;  // +0xF8: counts down to a StopAction at 0; −1 none
    f32 speed_ = 1;  // +0xFC
    f32 ratio_ = -1;  // +0x100: a ratio to set, −1 none
    i32 flags_ = 0;  // +0x104: ACT_NodeActionSet's flags
    bool variationPick_ = true;  // +0x108
    bool variationEnabled_ = false;  // the first-person puppet's: vt+0x148 reads +0x82C / +0x830
    i32 variationBase_ = -1;  // +0x830: the action the armed variation replaces
    i32 variationArmed_ = -1;  // +0x82C: the armed variation's action, −1 none
    i64 node_ = i64(u32(-1));  // +0x110 / +0x114
    Gear::Vec3 mbMove_;  // +0x118: the magic box's last move (vt+0x11C)
    i32 genericPick_ = 0;  // +0xF0: the generic map's last pick
    GenericActionMap* genericMap_ = nullptr;  // +0x218
    Gear::Vec3 mbFinal_;  // +0x124: the magic box's end in the world's axes (root motion)
    void* endContext_ = nullptr;  // +0x208
    EndCallback endCallback_ = nullptr;  // +0x210
    i32 generic_ = -1;  // +0x21C: the generic action asked for (PlayGenericAction)
    u8 plays_ = 0;  // ours: plays() (co-op)
};

}  // namespace Rabbids
