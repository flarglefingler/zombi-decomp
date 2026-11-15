#pragma once

#include "abi/handles.h"
#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x4E of the zombies' table, the punch (constructor 0x1009FC90, 0x80 bytes, vtable
// 0x10326048, on the attack base 0x1009FBE0 whose lists aren't used here; prio 3, channels 0x13,
// blocked 0x13): the punch's generic action (0x20001A) played facing the target; while the
// animation's hit window is live (the puppet's signal list 1001, +0x144) a connected punch sends its
// damage once to the target's first-person puppet (0x10010780: type 0x1008001, the zombie's sight,
// the damage, the zombie's position); it ends with the generic action. docs/gameplay/zombies.md 4.4.
namespace rabbids {

class Entity;

class zd_BehaviourPunch final : public zd_Behaviour {
public:
    i32 id() const override { return 0x4E; }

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

    zd_OBJRef* target_ = nullptr;  // +0x18
    i32 generic_ = -1;             // +0x1C
    f32 damage_ = 0;               // +0x20
    bool hit_ = false;             // +0x7C
    bool connected_ = false;       // +0x7D
    bool touching_ = false;        // +0x7E
};

}  // namespace rabbids
