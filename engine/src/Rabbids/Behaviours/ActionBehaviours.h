#pragma once

#include "Rabbids/Behaviours/Behaviour.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"

// The behaviours that play an action on their actor's puppet.
//   BehaviourAction        the common base of the behaviours that play an action or a generic action on the
//                          actor's puppet, ask for it again when entered and stop it when exited (no slot of its own)
//   BehaviourPairedAction  slot 0x3D: a generic action that two actors start together, each placed against the
//                          other's reference bone (the grabs, the finishing moves)
// Was: behaviour_action.h (BehaviourAction), behaviour_paired_action.h (BehaviourPairedAction).
// Docs: docs/player.md, Behaviours; docs/gameplay/zombies.md 4.4 (the grab-bite's paired actions).
namespace Rabbids {

class Puppet;
class Entity;

// The behaviours that play an action or a generic action on their actor's puppet (the gamecode's
// common base of the arms' 0x12, the hit behaviours 7 / 8 and others; its methods 0x1000E600,
// 0x1000E720, 0x1000EBC0, 0x1000EC20): what it asked for (+8 the action, +0xC the kit action it
// resolved to, +0x10 a generic action, +0x14 a sound, +0x18 / +0x19 PlayAction's b1 / b2), asked
// for again when it's entered (resumed), stopped when it exits. docs/player.md, Behaviours.
class BehaviourAction : public Behaviour {
public:
    // 0x1000E600: the action asked for before (or else the generic action) asked for again after
    // the puppet's current action is stopped (0x1025BFC0), then the sound (0x10274E90)
    void enter(bool resumed) override;

    // 0x1000E720: unless b2, the action stopped (0x1025BFC0, only when it's still the wanted one),
    // or else the generic action (0x1025BFE0)
    void exit(bool aborted) override;

protected:
    // 0x1000EBC0: an action played (0x1025BF60 -> the puppet's vt+0x128), the kit action kept
    void play(i32 action, bool b1, bool b2);

    // 0x1000EC20: a generic action played (0x1025BF90 -> the puppet's vt+0x140), the kit action kept
    void playGeneric(i32 generic, bool b1, bool b2);

    // The actor's puppet (+4 -> +0xBC; vt+0x94(0): itself for the player's first-person one)
    Puppet* puppet() const;

    i32 action_ = -1;     // +8
    i32 kitAction_ = -1;  // +0xC
    i32 generic_ = -1;    // +0x10
    i32 sound_ = -1;      // +0x14
    bool b1_ = false;     // +0x18
    bool b2_ = false;     // +0x19
};

// Behaviour 0x3D, the paired action (0xB0 bytes, base constructor 0x1000C9A0, vtable 0x1031A318;
// the zombie's class Rabbids/Behaviours/Zombies/ZombieGrabs.h, the player's Rabbids/Behaviours/Player/PlayerPaired.h):
// a generic action that two actors start together, each with the other as its partner, on the
// same update of the managers (0x10284E80's count): each waits for that update and for the
// partner's paired action of the same update, then plays its generic action, the puppet driving
// the actor (+0x1A4 = 2), and hooks its placement on the puppet's update (0x10090BA0): every
// frame the actor is moved so that its animation's reference bone (SnapBox1 for the grabs) goes
// toward the frame the alignment computes from both actors' (+0x5C's mode: 4 onto the partner's
// reference, the zombie's side of a grab; 5 turned to face the partner, the player's). The
// grab-bite's phases are pairs of them (docs/gameplay/zombies.md 4.4). Fields: +8 the state (0
// waiting, 1 playing, 2 played), +0xC the partner (its object's reference), +0x10 the frame the
// alignment aims at, +0x50 the generic action, +0x54 the update to start on, +0x58 the reference
// bone (0..3), +0x5C the alignment's mode (3 by default), +0x60 a fixed frame (mode 6; the
// identity by default), +0xA0 done once played, +0xA4 the root motion's scale (1, 1, 1).
class BehaviourPairedAction : public Behaviour {
public:
    // The behaviour's slot in the actors' tables (the argument of 0x1025D940)
    static constexpr i32 kBehaviourId = kBehaviourPairedAction;

    i32 id() const override { return kBehaviourId; }

    // 0x100A3360(generic, partner, update, reference, align, frame, done)
    void configure(i32 generic, const Entity* partner, u32 update, i32 reference, i32 align, bool done,
                   const Gear::Mat4& fixedFrame = {}, f32 verticalScale = 1.0f);

    i32 generic() const { return generic_; }     // +0x50
    u32 startUpdate() const { return update_; }  // +0x54

    // Ours (co-op, docs/after-finishing/coop.md 12.72): the player's side of a grab on a guest's own machine, whose zombie is the host's
    // (its copy here runs no paired action): played at once, without waiting for the partner's paired action of the same update
    void partnerlessSet(bool on) { partnerless_ = on; }

protected:
    // +8: where the paired action is
    enum State : i32 { kWaiting = 0, kPlaying = 1, kPlayed = 2 };

    // +0x5C: what the alignment aims this side's reference at (the list in align's comment below)
    enum AlignMode : i32 {
        kAlignOff = 0,
        kAlignPartnerReference = 1,  // the partner's reference
        kAlignOwnReference = 2,  // its own reference
        kAlignHalfway = 3,  // halfway between the two
        kAlignPartnerFaced = 4,  // the partner's, turned to face from the partner when the actors face away
        kAlignOwnFacing = 5,  // its own, with the object turned to face the partner
        kAlignFixedFrame = 6  // the fixed frame (+0x60)
    };

    // The update of both sides (the zombie's 0x10091A60; the player's 0x10101880, which also waits
    // while +0x54 is −1): 2 without a partner (0x10090330); waiting, on the update +0x54 with the
    // partner's paired action (0x1025D940(0x3D): pending, running or suspended) of the same update,
    // the generic action played (0x1025BF90(generic, 0, 0)), the actor following its puppet (+0x1A4
    // = 2) and `hook` set as the puppet's update delegate (0x10090BA0); playing, played once the
    // generic action has (0x1025BEA0); played, done with +0xA0; the steering's root motion scale
    // (+0x220) set to +0xA4, (1, 1, 1), its per-frame default. Aborted: 3.
    i32 pairedUpdate(bool abort, bool player, void (*hook)(void*));

    // vt+0x38 (the zombie's 0x10091530, the player's 0x100F66D0, the same through its own puppet):
    // the reference bone's transform in the generic action's kit action (0x100D14C0 on the
    // puppet's map with its category, whose pick among variations steps the random numbers) at
    // its current time, its length (0x102731E0) × the node's ratio (0x10273260): bone 0x9BD6CFAB,
    // 0x02DF9E11, 0x75D8AE87 or 0x9D9EEAFF by +0x58 (0x10273050); false without a puppet, a map or
    // the action
    bool reference(Gear::Mat4& out) const;

    // vt+0x34 (0x1025EC20): from two updates after the start, while both actors still ask for their
    // generic actions, the frame +0x10 this side's reference is to reach, by +0x5C (signal list 8000
    // on either puppet turns both sides' modes to 0, off); both actors' object matrices made upright
    // first. 1 the partner's reference, 2 its own, 3 halfway, 4 the partner's (turned to face from
    // the partner when the actors face away), 5 its own with the object turned to face the partner,
    // 6 the fixed frame (+0x60); then 4 and 5 tilted about the partner's / its own position to the
    // ground under the puppet (signal list 8001) or, without signal list 8002 on either, by the
    // slope between the two. False when it has nothing to aim at.
    bool align();

    // The placement hooks' common part (0x10091EB0 / 0x101061E0 up to the new matrix): the object's
    // matrix; when the alignment has a frame and the reference is there, moved so that its
    // reference (the reference × the matrix) turns toward the frame by 8·dt (0x102FEFB0) and moves
    // toward it by 8·dt kept to 0..1. `before` is the matrix as it was.
    Gear::Mat4 placement(Gear::Mat4& before);

    i32 state_ = kWaiting;  // +8
    OBJRef* partner_ = nullptr;  // +0xC
    Gear::Mat4 frame_;  // +0x10
    i32 generic_ = -1;  // +0x50
    u32 update_ = 0;  // +0x54
    i32 reference_ = 0;  // +0x58
    i32 align_ = kAlignHalfway;  // +0x5C
    Gear::Mat4 fixedFrame_;  // +0x60
    f32 verticalScale_ = 1.0f;  // +0xAC
    bool done_ = true;  // +0xA0
    bool partnerless_ = false;  // ours (co-op): partnerlessSet's
};

}  // namespace Rabbids
