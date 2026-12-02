#pragma once

#include "Abi/Handles.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Behaviours/BehaviourManager.h"

// ZombieSpecials: the special zombies' behaviours of the zombies' behaviour table.
//   BehaviourPunch           0x4E  the armoured zombie's punch: a generic action, damage sent in its hit window
//   BehaviourSpit            0x55  the spitter's menace, vomit and slime ball launched on a ballistic arc
//   BehaviourScream          0x5A  the screamer's menace and cry, which copies spawners and wakes the sleepers
//   BehaviourJammerTeleport  0x50  the radar jammer's vanishing and reappearing at one of her teleport points
// Was: behaviour_punch.h / behaviour_punch.cpp, behaviour_spit.h / behaviour_spit.cpp,
// behaviour_scream.h / behaviour_scream.cpp, behaviour_teleport.h / behaviour_teleport.cpp.
// Specified in docs/gameplay/zombies.md 4.4 and docs/gameplay/zombie_types.md 5.2, 8.2, 9.2, 9.3.

namespace Rabbids {

class Entity;

// Behaviour 0x4E of the zombies' table, the punch (constructor 0x1009FC90, 0x80 bytes, vtable
// 0x10326048, on the attack base 0x1009FBE0 whose lists aren't used here; prio 3, channels 0x13,
// blocked 0x13): the punch's generic action (0x20001A) played facing the target; while the
// animation's hit window is live (the puppet's signal list 1001, +0x144) a connected punch sends its
// damage once to the target's first-person puppet (0x10010780: type 0x1008001, the zombie's sight,
// the damage, the zombie's position); it ends with the generic action. docs/gameplay/zombies.md 4.4.
class BehaviourPunch final : public Behaviour {
public:
    i32 id() const override { return kBehaviourPunch; }

    // vt+0x40 (0x100A11D0): the target (its object's reference), the generic action, the damage and
    // whether the prepare connected (+0x7D); the hit and the contact cleared
    void configure(const Entity* target, i32 generic, f32 damage, bool connected);

    // 0x100A0B30: the puppet's speed category 2, the generic action played (0x1025BF90)
    void enter(bool resumed) override;

    // 0x100A0F20: 0x100A0E40 (aborted 3; the generic action over: done; else the hit window's
    // hook, vt+0x3C 0x100A0500, or outside it vt+0x38 0x1009FDE0, and the command facing the
    // target), then, running, the contact with the player's soft collision (bit 2 of the bits met)
    // kept, which stops the root motion (the steering's +0x21C)
    i32 update(f32 dt, bool abort) override;

    // 0x100A0B70: the generic action stopped (0x1025BFE0)
    void exit(bool aborted) override;

    bool hit() const { return hit_; }  // +0x7C

private:
    // vt+0x3C (0x100A0500): once per window
    void hitWindow();

    OBJRef* target_ = nullptr;  // +0x18
    i32 generic_ = -1;             // +0x1C
    f32 damage_ = 0;               // +0x20
    bool hit_ = false;             // +0x7C
    bool connected_ = false;       // +0x7D
    bool touching_ = false;        // +0x7E
};

// Behaviour 0x55 of the zombies' table, the spitter's spit (constructor 0x100ADF10, 0x18 bytes,
// vtable 0x103263E4, factory 0x100911D0; prio 4, channels 0, blocked 0xB7; the brain's state 0x1D
// starts it, 0x100B8A30): the menace (generic 0x200020, kit 523 STD_PREPARE_SPIT) then the vomit
// (0x200021, 524 STD_SPIT), each a play-generic behaviour (0x3E) on the zombie, facing and
// looking at the target every frame; once the vomit's hit window (signal list 1001) opens, the
// slime ball (m_Spitter_Projectile) launched from the chin at the target's eye on a ballistic
// arc. docs/gameplay/zombie_types.md 5.2.
class BehaviourSpit final : public Behaviour {
public:
    i32 id() const override { return kBehaviourSpit; }  // 0x100ADFE0

    // 0x100AE6F0 (shared with the grab): the target (its object's reference; none for a dead one)
    void configure(const Entity* target);

    // 0x100ADFF0: no sub-behaviour, not launched; resumed, the target dropped; else the menace
    // played (the table's 0x3E, 0x10092E90; 0x10091DB0(0x200020, 0, 0, −1), started at once
    // 0x10253F60), phase 1
    void enter(bool resumed) override;

    // 0x100AE1E0: 3 aborted; 2 without the target or its entity; phase 1: the menace ended, the
    // vomit started (phase 2), or 2 when it failed; phase 2: ended, 1 (2 when it failed), else the
    // launch once the puppet's list 1001 is live (+0x14); every frame, a command facing and
    // looking at the target (0x1025B880)
    i32 update(f32 dt, bool abort) override;

    // 0x100AE0F0: a sub-behaviour still running killed (0x10097990 with 0), released
    void exit(bool aborted) override;

private:
    // 0x100AE2A0..0x100AE5C7: the slime ball
    void launch(Entity& target);

    OBJRef* target_ = nullptr;  // +8
    i32 phase_ = 0;                // +0xC
    BehaviourHandle sub_;       // +0x10
    bool launched_ = false;        // +0x14
};

// Behaviour 0x5A of the zombies' table, the screamer's scream (constructor 0x100ACF60, 0x18 bytes,
// vtable 0x10326360; prio 5, channels 0, blocked 2; the brain's state 0x1E starts it, 0x100B87C0):
// the menace (generic 0x20003A, 525 STD_PREPARE_SCREAM) with the burst on his chest, then the cry
// (0x20003B, 526 STD_SCREAM), facing his target throughout; on the cry's hit window (signal list
// 1001) or at its end, once, the scream: up to m_Screamer_NbZombiToSpawn of his listed spawners
// copied (the nearest first), the sleepers within m_Screamer_AwakeSleepersRadius woken, and the
// first player sent a paf 0x200000. docs/gameplay/zombie_types.md 9.2, 9.3.
class BehaviourScream final : public Behaviour {
public:
    i32 id() const override { return kBehaviourScream; }  // 0x100AD000

    // vt+0x34 (0x100AD970): the target (its object's reference, +8)
    void configure(OBJRef* target) { target_ = target; }

    // 0x100AD010: no sub-behaviour; resumed, the target dropped; else the menace played (the
    // table's 0x3E, 0x10092E90; 0x10091DB0(0x20003A, 0, 0, −1), started at once 0x10253F60), phase
    // 0, the burst (0x100987C0 -> CharacterVFX 0x10269CC0)
    void enter(bool resumed) override;

    // 0x100AD230: 3 aborted; 2 without the target or its entity (0x10090330); phase 0: the
    // menace over, the cry (phase 1), or 2 when it failed; phase 1: running, the first puppet's
    // list 1001 (+0x144); over, 1 (2 when it failed) and the signal its success; the scream once
    // on the signal; every frame a command facing and looking at the target (0x1025B880)
    i32 update(f32 dt, bool abort) override;

    // 0x100AD130: aborted, the burst cut (0x100987E0 -> 0x10269D20); a sub-behaviour still running
    // killed (0x10097990 with 0), released
    void exit(bool aborted) override;

private:
    // 0x100AD230's scream (+0x14 once)
    void scream();

    OBJRef* target_ = nullptr;  // +8
    BehaviourHandle sub_;       // +0xC
    i32 phase_ = 0;                // +0x10
    bool screamed_ = false;        // +0x14
};

// Behaviour 0x50 of the zombies' table, the radar jammer's teleport (constructor 0x100A5DC0, 0x14
// bytes, vtable 0x103261EC, factory 0x10091170; prio 5, channels 0, blocked 6; the brain's state
// 0x1C starts it, 0x100B7DD0): her hit-teleport reaction (generic 0x8002F, 602), then she's gone:
// her body hidden and switched off, her look off, a ghost running off with its trail; every second
// a whisper from one of her teleport points; after m_JammerTimeBeforeReappearing plus a draw (4 to
// 11 s) she's back at a point at least 2 m from the player and off his view (any point when none
// is), facing him, with her look and a flash. While it runs the paf receiver skips her (no damage).
// docs/gameplay/zombie_types.md 8.2.
class BehaviourJammerTeleport final : public Behaviour {
public:
    i32 id() const override { return kBehaviourJammerTeleport; }

    // vt+0x34 (0x100A6780): the target (its object's reference, +0x10)
    void configure(OBJRef* target) { target_ = target; }

    // 0x100A5EA0: the clocks −1, the puppet's action stopped (0x1025BFC0) and the hit-teleport
    // played (0x1025BF90(0x8002F, 0, 0)), the actor following its puppet (+0x1A4 = 2)
    void enter(bool resumed) override;

    // 0x100A5FE0: 3 aborted. Before she's gone (+0xC < 0): once the reaction's over (0x1025BEA0),
    // she goes; after (+0xC ≥ 0): both clocks run, past the reappearance's time she's back (done),
    // else each second a whisper
    i32 update(f32 dt, bool abort) override;

    // 0x100A5F00: the next reappearance's and re-attack's draws (+0xCC8, +0xCCC); her body shown and
    // switched on again, the ghost ended
    void exit(bool aborted) override;

private:
    // 0x100A5FE0's vanishing: her body hidden and off, her look off, the ghost made facing the
    // target (else along her sight), her disappearing voice (item 0x39)
    void vanish();

    // 0x100A5FE0's reappearance: the ghost ended, a teleport point drawn, she's placed there facing
    // the player, her look back, item 0x38 and the flash
    void reappear();

    f32 whisperClock_ = -1;     // +8: the whisper's second
    f32 goneClock_ = -1;        // +0xC: −1 before she's gone
    OBJRef* target_ = nullptr;  // +0x10
};

class BunnyActor;

// Ours (co-op, docs/after-finishing/coop.md 12.23): what a guest shows of the host's teleport (CoopLink::JammerEvent) on its replica of
// her, whose behaviours don't run: the vanishing's (1: her body hidden and off, her look off, the ghost along `at`, her voice), the
// whisper's at her teleport point `point` (2) and the reappearance's with the exit's (3: the ghost ended, her look, the sound, the flash,
// her body shown and on). Where she reappears is her pose's
void jammerTeleportShown(BunnyActor& zombie, i32 event, const Gear::Vec3& at, i32 point);

}  // namespace Rabbids
