#pragma once

#include "abi/handles.h"
#include "rabbids/behaviours/behaviour.h"
#include "rabbids/behaviours/behaviour_manager.h"

// Behaviour 0x55 of the zombies' table, the spitter's spit (constructor 0x100ADF10, 0x18 bytes,
// vtable 0x103263E4, factory 0x100911D0; prio 4, channels 0, blocked 0xB7; the brain's state 0x1D
// starts it, 0x100B8A30): the menace (generic 0x200020, kit 523 STD_PREPARE_SPIT) then the vomit
// (0x200021, 524 STD_SPIT), each a play-generic behaviour (0x3E) on the zombie, facing and
// looking at the target every frame; once the vomit's hit window (signal list 1001) opens, the
// slime ball (m_Spitter_Projectile) launched from the chin at the target's eye on a ballistic
// arc. docs/gameplay/zombie_types.md 5.2.
namespace rabbids {

class Entity;

class zd_BehaviourSpit final : public zd_Behaviour {
public:
    i32 id() const override { return 0x55; }  // 0x100ADFE0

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

    zd_OBJRef* target_ = nullptr;  // +8
    i32 phase_ = 0;                // +0xC
    zd_BehaviourHandle sub_;       // +0x10
    bool launched_ = false;        // +0x14
};

}  // namespace rabbids
