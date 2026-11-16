#pragma once

#include "Rabbids/Behaviours/ActionBehaviours.h"

// PlayerPaired: the player's side of a zombie's grab, bite or throw-off.
//   BehaviourPairedPlayer (slot 0x3D): plays the player's generic action of the grab's phase on the first-person
//   puppet, while the placement turns the player to face the zombie and keeps its move short of the level.
// Was: behaviour_paired_player.h / behaviour_paired_player.cpp.
// Specified in docs/gameplay/zombies.md 4.4 (the paired actions) and docs/player.md (Behaviours, the paired action).

// The player's paired action (behaviour 0x3D of the player's table: vtable 0x1031ABE0, factory
// 0x1000DAC0, also the default of 0x100A1970; prio 5, channels 0x12, blocked 0x12, so it displaces
// the walk, the run and the arms): the player's side of a grab's phase, its generic action played
// on the first-person puppet, the player turned to face the zombie by its placement.
// docs/gameplay/zombies.md 4.4.
namespace Rabbids {

class BehaviourPairedPlayer final : public BehaviourPairedAction {
public:
    // 0x100F7E40: the first-person puppet's soft collision excludes bits 6 (0x100130C0(6, 0): the
    // player's and the zombies')
    void enter(bool resumed) override;

    // 0x10101880 (the base's, waiting while +0x54 is −1)
    i32 update(f32 dt, bool abort) override;

    // 0x100F9B20: the actor following itself again; the puppet's update delegate cleared; after the
    // bites, the throw-offs and the deaths (the generic actions 0x200003, 0x200004, 0x200007,
    // 0x200008, 0x20000B..0x20000E, 0x20001B, 0x200049; 0x200014, 0x200015, 0x200024, 0x200029,
    // 0x20002A, 0x20002C, 0x20002D, 0x200030, 0x200031, 0x200034, 0x200035, 0x200038, 0x200039,
    // 0x200042, 0x200043, 0x200047, 0x20004C, 0x20004D), or without a live partner: the soft
    // collision's bits back, the weapon raised (0x100E5870(1)) when the player lives outside a
    // crouch area and deep water, and the grab let go (PlayableActor::grabLetGo); the soft
    // collision's bits back
    void exit(bool aborted) override;

private:
    // 0x101061E0, the puppet's update delegate: the placement's matrix, its move kept short of the
    // level: a ray from each of the DYN's three shapes that are on (DYN_ZDM*, its centre before
    // the move to after, lengthened by its size) against world 0 (query mask 0x1002, the objects
    // the DYN doesn't collide with ignored, context 2), the move cut to the nearest hit's share of
    // its ray (none when a hit is within the shape's size); then given to the puppet as a target
    // block (vt+0xD8)
    void place();
    static void placeThunk(void* self) { static_cast<BehaviourPairedPlayer*>(self)->place(); }
};

}  // namespace Rabbids
