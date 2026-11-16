#pragma once

#include "Rabbids/Behaviours/behaviour_action.h"
#include "Rabbids/Weapons/DamageInfo.h"

// The hit behaviours' base (0x88 bytes, constructor 0x1025FCC0, vtable 0x103464C0; the player's 7
// and 8, the zombies' 7, 8 and 9 build on it): the paf that hurt the actor (+0x20, a copy), the
// damage applied when it's entered (0x10260620 -> 0x1025FDE0), and an update that ends once the
// reaction it played is over, or turns into the death's generic action (+0x78) when the hit killed
// an actor standing (0x10261D10). docs/gameplay/melee.md 5.3, 7.2.
namespace Rabbids {

class BehaviourHit : public BehaviourAction {
public:
    // 0x10262550: the values a receiver gives (the player's 0x100E26C0, which then sets +0x78 to
    // 0x100000): +0x24 the type, +0x34 the damage, +0x38 the impulse, +0x3C the position, +0x28 the
    // direction, +0x48 the weapon type, the sender (0x1025C820), +0x50, +0x70, +0x7D `animate`,
    // +0x7C `kill`, +0x7E cleared
    void init(f32 damage, f32 impulse, u32 type, bool kill, bool animate, Gear::Vec3 pos, Gear::Vec3 dir,
              i32 weaponType, EntityHandle sender);

    // 0x10262650: from a paf (copied, 0x1006D230): +0x7C its type's bit 0x800000, +0x7D set, +0x7E
    // cleared, +0x8B `b`, +0x90 and +0x89 / +0x8A cleared
    void init(const DamageInfo& paf, bool b);

    // 0x10260620: the action behaviour's enter (0x1000E600), the death's generic action (+0x78, the
    // actor's vt+0x144), then the damage (0x1025FDE0)
    void enter(bool resumed) override;

    // 0x10261D10
    i32 update(f32 dt, bool abort) override;

    const DamageInfo& paf() const { return paf_; }
    bool killed() const { return killed_; }  // +0x81

protected:
    // 0x1025FDE0: the damage (+0x34) taken from the health (the head's with +0x7F), all of it with
    // +0x7C, through the actor's vt+0xE0 with the notice; killed (+0x81) when that took the last of
    // it, then the actor's vt+0x15C with the type; the actor's vt+0x164 with the attacker's
    // playable actor (the sender's vt+0xAC); a player's kill of a zombie credited to its game player
    // (the score's event, the weapon kills, the kill count: docs/gameplay/score.md 2). [I] The
    // attacker's damage statistic (+0x370), the achievements and the tracking counters (0x102E1280)
    // and a damage power-up's boost (the game manager's +0x4C8 / +0x400) aren't mirrored
    void apply();

    DamageInfo paf_;               // +0x20
    i32 deathGeneric_ = -1;    // +0x78
    bool kill_ = false;        // +0x7C: the paf takes all the health
    bool animate_ = false;     // +0x7D: the reaction's generic action is played
    bool genericB1_ = false;   // +0x7E: its b1
    bool m_UseHeadHealth = false;        // +0x7F: a headshot (the head's health with m_UseHeadHealth)
    bool leg_ = false;         // +0x80
    bool killed_ = false;      // +0x81
    bool b8B_ = false;         // +0x8B
};

}  // namespace Rabbids
