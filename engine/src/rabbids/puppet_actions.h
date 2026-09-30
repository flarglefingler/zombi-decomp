#pragma once

#include "abi/handles.h"
#include "core/math.h"

// The puppets' actions (rabbids::Puppet, the base of HumanPuppetFPS; constructor 0x102708B0;
// docs/formats/animation.md 5): the action node the puppet plays on its object's action kit, the
// action it wants (PlayAction), the per-frame request that sets it on the node, and the variables
// the first-person puppet weighs the action's tree with (0x1007A8A0). All through the ACT_*
// natives of the AI function table.
namespace rabbids {

// What 0x1007A8A0 weighs the tree of the current action with.
struct PuppetAnimationInputs {
    f32 speed = 0;       // puppet +0x264: the speed the steering measured (+0x500, copied in the after-apply)
    f32 maxSpeed = 0;    // vt+0xA4 (0x1027E370): the steering's maximum for the gait
    f32 stamina = 1;     // the actor's +0xC34 (actor vt+0xAC -> vt+0x12C -> +0xC34)
    zd_MTH_tt_Curve* restCurve = nullptr;  // +0x688, m_Animation_StaminaBlendFilter_Resting
    zd_MTH_tt_Curve* runCurve = nullptr;   // +0x680, m_Animation_StaminaBlendFilter_Running
};

class PuppetActions {
public:
    // An end callback (+0x208 its object, +0x210 its function), called once with the action and
    // why it ended (0x10272DA0): 0 finished, or missing from the kit; 1 stopped; 2 another action
    // was asked for. Setting one (0x1025BC10) replaces the last.
    using EndCallback = void (*)(void* context, i32 action, i32 reason);

    // Puppet init's part (0x10275DC0): the object's action kit (+0xE4, OBJ_MDFGet class 15), the
    // tree (vt+0x114 = 0x10271DE0: ACT_TreeClear, and one action node at the root, +0x110), made
    // the component's current action node (ACT_CurActionNodeSet), and StopAction of +0xE8.
    void init(zd_OBJ* object);

    // Puppet::PlayAction (0x10273710): the action (+0xE8), the kit action it resolves to (+0xEC,
    // vt+0x148: a random pick among its variations), a new request (+0xF4), speed 1, the set flags
    // (+0x104); the previous action's end callback gets reason 2.
    void play(i32 action, bool b1, bool b2, i32 flags);
    // Puppet::StopAction (0x10273800): when it's the current action, its end callback (reason 1)
    // and no action.
    void stop(i32 action);
    // 0x1025BC10's part: the end callback of the action asked for.
    void endCallbackSet(void* context, EndCallback fn);

    // vt+0x134 (0x10273880, from 0x102751A0): the action on the node when it isn't the one wanted
    // (ACT_NodeActionSet, and the magic box's end ACT_MBFinalPosGet), its speed
    // (ACT_NodeActionSpeedSet), a pending ratio (ACT_NodeRatioSet); the end callback when the
    // node's action finished or the wanted one isn't in the kit.
    void request(f32 dt, zd_OBJ* object);
    // 0x1007A8A0's end (HumanPuppetFPS vt+0x78): the current action's weights as variables 0, 1,
    // 2... of its item 0's tree, each at least 0.01 (docs/formats/animation.md 5.3).
    void variablesSet(const PuppetAnimationInputs& in);

    // vt+0x118 (0x10271EC0): the custom flags (u16_CustomFlags) of the kit action's item the node
    // plays (item 0 when the node plays another action), 0 when there's no such action, it has no
    // item, or the node finished it (unless +0xF6).
    u32 customFlags() const;
    // 0x10273350 (zd_: its name isn't known): false while `action` is the wanted one (+0xE8) and
    // its kit action (+0xEC) is valid, unless the node plays the kit action and finished it with no
    // new request; true otherwise (another action, none, no kit, an invalid kit action).
    bool zd_NotPlaying(i32 action) const;

    i32 action() const { return action_; }        // +0xE8
    i32 kitAction() const { return kitAction_; }  // +0xEC
    zd_MDF* kit() const { return kit_; }          // +0xE4
    i64 node() const { return node_; }            // +0x110

private:
    i32 pick(i32 action) const;       // vt+0x148 (0x10076290 -> 0x10272CB0)
    void end(i32 action, i32 reason);  // 0x10272DA0

    zd_MDF* kit_ = nullptr;        // +0xE4
    i32 action_ = -1;              // +0xE8
    i32 kitAction_ = -1;           // +0xEC
    bool requested_ = false;       // +0xF4: a PlayAction to set on the node
    bool b1_ = false, b2_ = false; // +0xF5, +0xF6 (the variations', not mirrored)
    f32 timer_ = -1;               // +0xF8: counts down to a StopAction at 0; −1 none
    f32 speed_ = 1;                // +0xFC
    f32 ratio_ = -1;               // +0x100: a ratio to set, −1 none
    i32 flags_ = 0;                // +0x104: ACT_NodeActionSet's flags
    bool variationPick_ = true;    // +0x108
    i64 node_ = i64(u32(-1));      // +0x110 / +0x114
    core::Vec3 mbFinal_;           // +0x124: the magic box's end in the world's axes (root motion)
    void* endContext_ = nullptr;   // +0x208
    EndCallback endFn_ = nullptr;  // +0x210
    i32 generic_ = -1;             // +0x21C: the generic action asked for (PlayGenericAction)
};

}  // namespace rabbids
