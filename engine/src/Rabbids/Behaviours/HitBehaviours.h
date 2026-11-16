#pragma once

#include "Rabbids/Behaviours/ActionBehaviours.h"
#include "Rabbids/Weapons/DamageInfo.h"

// The behaviours of an actor that has been hit.
//   BehaviourHit         the common base (no slot of its own; the player's 7 and 8 and the zombies' 7, 8 and 9 build
//                        on it): copies the paf that hurt the actor, takes the damage when entered and plays the
//                        reaction until it is over, or the death's generic action when the hit killed
//   BehaviourHitLanding  slot 0xE: the hit of a fall (the landing's front or back generic, the splash of a kill)
//   BehaviourHitSurface  slot 0xD: the hit a surface does to an actor standing on it (a paf of type 0x4000)
// Was: behaviour_hit.h (BehaviourHit), behaviour_hit_landing.h (BehaviourHitLanding), behaviour_hit_surface.h
// (BehaviourHitSurface), each with its .cpp.
// Docs: docs/gameplay/melee.md 5.3 and 7.2; docs/gameplay/zombies.md 5.10; docs/gameplay/score.md 2.
namespace Rabbids {

class Entity;

// The hit behaviours' base (0x88 bytes, constructor 0x1025FCC0, vtable 0x103464C0; the player's 7
// and 8, the zombies' 7, 8 and 9 build on it): the paf that hurt the actor (+0x20, a copy), the
// damage applied when it's entered (0x10260620 -> 0x1025FDE0), and an update that ends once the
// reaction it played is over, or turns into the death's generic action (+0x78) when the hit killed
// an actor standing (0x10261D10). docs/gameplay/melee.md 5.3, 7.2.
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
    void init(const DamageInfo& paf, bool flag8B);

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

    DamageInfo paf_;           // +0x20
    i32 deathGeneric_ = -1;    // +0x78
    bool kill_ = false;        // +0x7C: the paf takes all the health
    bool animate_ = false;     // +0x7D: the reaction's generic action is played
    bool genericB1_ = false;   // +0x7E: its b1
    bool m_UseHeadHealth = false;    // +0x7F: a headshot (the head's health with m_UseHeadHealth)
    bool leg_ = false;         // +0x80
    bool killed_ = false;      // +0x81
    bool b8B_ = false;         // +0x8B
};

// Vtable 0x10324478; factory 0x10090CE0 (zombie behaviour 0xE).
class BehaviourHitLanding : public BehaviourHit {
public:
    i32 id() const override { return kBehaviourHitLanding; }
    void configure(bool quiet, f32 damage, f32 impulse, Gear::Vec3 normal, Gear::Vec3 surfaceVelocity, f32 height);
    void enter(bool resumed) override;

private:
    Gear::Vec3 normal_, surfaceVelocity_, sight_;  // +0x88, +0x94, +0xA0
    f32 height_ = 0;                              // +0xAC
    bool quiet_ = false;                          // +0xB0
};

// The hit a surface does to an actor standing on it, behaviour 0xD (0x88 bytes, the hit base's size
// under vtable 0x10324374; the zombie's table's factory, or the same class the actor's vt+0x124
// (0x10254890) makes without one): the damage of a paf of type 0x4000, the one an actor with
// m_GMat_Check sends itself from the game material's record (Actor::surfaceDamage, 0x10254FF0).
// Initialised by 0x10262900 with the damage and the sender (no direction, impulse, position or
// weapon), enter 0x10261830, the hit base's update (0x10261D10); priority 5, channels 2 and 4, blocked
// the same (0x100914B0, 0x10091480). The player doesn't use it: its own paf receiver (0x100E16D0)
// starts its hit behaviour for every type. docs/gameplay/zombies.md 5.10.
class BehaviourHitSurface final : public BehaviourHit {
public:
    i32 id() const override { return kBehaviourHitSurface; }

    // 0x10262900: +0x34 the damage, +0x38 the impulse and +0x3C the position cleared, +0x28 the
    // direction (0, 1, 0), +0x48 the weapon type -1, the sender (0x1025C820: its handle, none for
    // none), +0x50 and +0x70 cleared, +0x7D set (the reaction is played), +0x7C and +0x7E cleared
    void initSurface(f32 damage, Entity* sender);

    // 0x10261830: the hit base's enter (the action's, the death's generic, the damage), then for a
    // standing actor with an enemy puppet the generic 0x80019 (the puppet's vt+0x1BC) and the hit
    // effect of m_CharacterVFX at level 1 on the Spine (0x10267A00)
    void enter(bool resumed) override;
};

}  // namespace Rabbids
