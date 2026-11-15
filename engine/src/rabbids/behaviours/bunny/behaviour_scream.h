#pragma once

#include "abi/handles.h"
#include "rabbids/behaviours/behaviour.h"
#include "rabbids/behaviours/behaviour_manager.h"

// Behaviour 0x5A of the zombies' table, the screamer's scream (constructor 0x100ACF60, 0x18 bytes,
// vtable 0x10326360; prio 5, channels 0, blocked 2; the brain's state 0x1E starts it, 0x100B87C0):
// the menace (generic 0x20003A, 525 STD_PREPARE_SCREAM) with the burst on his chest, then the cry
// (0x20003B, 526 STD_SCREAM), facing his target throughout; on the cry's hit window (signal list
// 1001) or at its end, once, the scream: up to m_Screamer_NbZombiToSpawn of his listed spawners
// copied (the nearest first), the sleepers within m_Screamer_AwakeSleepersRadius woken, and the
// first player sent a paf 0x200000. docs/gameplay/zombie_types.md 9.2, 9.3.
namespace rabbids {

class Entity;

class zd_BehaviourScream final : public zd_Behaviour {
public:
    i32 id() const override { return 0x5A; }  // 0x100AD000

    // vt+0x34 (0x100AD970): the target (its object's reference, +8)
    void configure(zd_OBJRef* target) { target_ = target; }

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

    zd_OBJRef* target_ = nullptr;  // +8
    zd_BehaviourHandle sub_;       // +0xC
    i32 phase_ = 0;                // +0x10
    bool screamed_ = false;        // +0x14
};

}  // namespace rabbids
