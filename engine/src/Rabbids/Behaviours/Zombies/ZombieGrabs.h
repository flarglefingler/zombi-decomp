#pragma once

#include "Abi/Handles.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Behaviours/BehaviourManager.h"
#include "Rabbids/Behaviours/ActionBehaviours.h"

// ZombieGrabs: the zombie's grab-bite and the zombie's side of its paired phases.
//   BehaviourGrab         (slot 0x39) the grab-bite: a phase machine of paired actions on the zombie and the player
//                         (grab, struggle, bite, feeding)
//   BehaviourPairedBunny  (slot 0x3D) the zombie's paired action: one phase of a grab, placing the zombie so that its
//                         reference bone meets the player's
// The crouch-area and ladder grabs, which share the same pair, are in ZombieEnvironmentGrabs.h.
// ZombieGrabs.cpp is built with -ffp-contract=off, ZombieEnvironmentGrabs.cpp is not (the old grab file was split in two
// on purpose in wave 4.1c, so that each half keeps its own float contraction).
//
// Was: behaviour_grab.h / behaviour_grab.cpp, behaviour_paired_bunny.h / behaviour_paired_bunny.cpp.
// Specified by docs/gameplay/zombies.md 4.4 and docs/player.md, Behaviours.

namespace Rabbids {

class Actor;
class Entity;
class PlayableActor;

// Behaviour 0x39 of the zombies' table, the grab-bite (constructor 0x100A19C0, 0x8C bytes, vtable
// 0x1032611C, factory 0x10091110; prio 4, channels 0, blocked 0xB7; the brain's transition into
// its state 0x14 starts it, 0x100B0510): a phase machine of paired actions (behaviour 0x3D) on the
// zombie and the player, each phase waiting for the zombie's to end. The grab (0x200001; aiming
// 0x200009; a crawler's 0x200005 / 0x20000A; in a crouch area 0x200022), for a crawler the struggle
// (0x200018 / 0x200044 ...: a press in time throws it off, 0x200014, and kills it), else the bite
// (0x20000B; lethal 0x20000C, the jammer's 0x20001B), whose hit (the zombie's signal list 1001, or
// its end) takes m_DamageFirstattack, or all the health when lethal; over a dead player the zombie
// feeds (behaviour 0x3E, 0x20000F). docs/gameplay/zombies.md 4.4.
class BehaviourGrab final : public Behaviour {
public:
    i32 id() const override { return kBehaviourGrab; }

    // 0x100AE6F0: the target (its object's reference; none, 0x100B0510 passes it for a dead one)
    void configure(const Entity* target);

    // 0x100A1BD0
    void enter(bool resumed) override;

    // 0x100A20A0: 3 aborted; 2 without the target or its playable actor; the phase's step
    i32 update(f32 dt, bool abort) override;

    // 0x100A1E80
    void exit(bool aborted) override;

    // Ours (co-op, docs/after-finishing/coop.md 12.72): a guest's counter of a grab, from its machine; and on a guest's
    // machine, the struggle's prompt shown or hidden and the counter's press read, as update does them for the local player
    bool coopCounter(u8 from);
    static void coopCounterPrompt(bool on, bool injector = false);
    static bool coopCounterPressed(bool injector);
    static bool coopHasDose();
    static void coopInject();

private:
    // 0x100A1920 (the zombie, the default class Rabbids/Behaviours/Zombies/ZombieGrabs.h) / 0x100A1970
    // (the player, Rabbids/Behaviours/Player/PlayerPaired.h): the actor's table's 0x3D (0x1025D300) or the
    // default; 0x100A3360(generic, partner, update, 0, align, the identity, done); started at once
    // (0x10253F60), its handle kept in `handleToKeep` or dropped
    // (partnerless: ours, co-op: a guest's body runs no paired action, so the zombie's side plays without waiting for one)
    void pair(Actor& on, bool zombieSide, Actor& partner, i32 generic, u32 startUpdate, i32 alignMode, bool done,
              BehaviourHandle* handleToKeep, bool partnerless = false);

    // 0x100A3440: the bite, once (+0x18)
    void bite(Actor& player);

    // Ours (co-op, step C9): the grab of a guest's body: the zombie's side of the phases, the bite sent to the guest
    i32 updateRemote(Actor& player);

    // The phases (+0x14), in the order a grab goes through them; each one waits for the zombie's paired action of the
    // phase before it starts the next.
    enum Phase : i32 {
        kPhaseStart = 1,      // waiting for the player's weapon to be lowered, then the grab pair starts
        kPhaseGrab = 2,       // the grab pair runs; its end starts the struggle pair (and its prompt)
        kPhaseStruggle =
            3,   // the struggle pair runs, the player may press the counter; its end starts the bite lead-in
        kPhaseBiteLeadIn = 4, // the pair before the bite runs; its end starts the bite pair
        kPhaseBite = 5,       // the bite pair runs: the bite on its hit signal or at its end, then feeding or done
        kPhaseFeed = 6        // the zombie feeds on the dead player (behaviour 0x3E)
    };

    OBJRef* target_ = nullptr;  // +8
    BehaviourHandle paired_;    // +0x10: the zombie's paired action of the phase
    i32 phase_ = kPhaseStart;   // +0x14
    bool bitten_ = false;       // +0x18
    bool thrownOff_ = false;    // +0x19: the struggle's press came in time
    bool struggle_ = false;     // +0x1A
    bool bites_ = false;        // +0x1B: the bite takes health
    bool remote_ = false;       // ours: the target is a guest's body (updateRemote)
    bool lethal_ = false;       // +0x1C
    bool crouchArea_ = false;   // +0x1D: the player was in a crouch area
    bool prompt_ = false;       // +0x61: the struggle's prompt is up
};

// The zombies' paired action (behaviour 0x3D of their table: vtable 0x10324268, factory
// 0x10091270, also the default of 0x100A1920; prio 4, channels 0, blocked 0xB7): the zombie's side
// of a grab's phase, which places the zombie so that its reference bone meets the player's.
// docs/gameplay/zombies.md 4.4.
class BehaviourPairedBunny final : public BehaviourPairedAction {
public:
    // (enter vt+0x10: 0x1019F8A0, nothing)
    // 0x10091A60
    i32 update(f32 dt, bool abort) override;

    // 0x10091790: the actor following itself again (+0x1A4 = 0), the puppet's update delegate
    // cleared (+0x220, +0x228); the generic action isn't stopped
    void exit(bool aborted) override;

private:
    // 0x10091EB0, the puppet's update delegate: the placement's matrix (its position, sight, up and
    // look) given to the puppet as a target block (0x100909D0, vt+0xD8)
    void place();
    static void placeThunk(void* self) { static_cast<BehaviourPairedBunny*>(self)->place(); }
};

}  // namespace Rabbids
