#pragma once

#include <memory>
#include <vector>

#include "rabbids/behaviour_manager.h"
#include "rabbids/behaviour_table.h"
#include "rabbids/entity.h"

// rabbids::Actor (hash 0xF3DCCF95, size 0x378, registration 0x10256C30, constructor 0x10256C10;
// base rabbids::Entity): an entity that moves through behaviours, the player's (rabbids::
// PlayableActor) and the zombies' (through rabbids::ActorDetector, rabbids::BunnyActor). It holds the
// health (m_Health +0x1B4, its maximum +0x2C0), the controller (+0x2F0: the machine that starts
// the behaviours; the player's is rabbids/player_controller.h), the behaviour manager (+0x320) and
// its table (+0x324), and the fall's reference height (+0x304). Its reflected fields are the
// damage's (the combo, the explosions, the burn), the death's (m_DeathDuration, m_DecayDuration,
// m_KeepCadaver) and the path finding's (m_PathFindLayer, m_PathFindRecomputeCoef): what's
// mirrored reads them where it uses them. docs/player.md, The actor's behaviours;
// docs/gameplay/zombies.md 2.1; docs/gameplay/melee.md.
namespace rabbids {

class Actor : public Entity {
public:
    Actor(const reflx::View& values, const char* className);

    // --- Health ---
    // +0x1B4 m_Health: the reflected value, then the health (vt+0xE0 writes it)
    f32 health() const { return health_; }
    // +0x2C0: the maximum, m_Health as the reset (0x10256AC0) found it
    f32 maxHealth() const { return maxHealth_; }
    // vt+0xE0 (0x10255280): the health set (head health +0x1B8 with `head` and m_UseHeadHealth),
    // at least 0. [I] The player's clamps (0x101242B0's game state, the game flow's +0x106C at 1,
    // the maximum) and vt+0x12C's death notice (0x102558A0, with `notify`) aren't mirrored.
    virtual void healthSet(f32 value, bool head, bool notify);
    // 0x1019A350: alive (+0x1B4 > 0)
    bool alive() const { return health_ > 0.0f; }
    // vt+0x114 (the zombie's 0x1006D5A0): dead, the health (0x10255200(0)) or the head health when
    // it's used (0x10255200(1)) at 0
    bool dead() const { return health_ == 0.0f || (useHeadHealth_ ? headHealth_ : health_) == 0.0f; }
    // vt+0x1A8: the death behaviour's start hook (the zombie's 0x10095D50); nothing by default
    virtual void deathStart() {}

    // --- The behaviours (+0x320; docs/player.md, Behaviours) ---
    const zd_BehaviourManager& behaviours() const { return behaviours_; }
    zd_BehaviourManager& behavioursMutable() { return behaviours_; }
    // +0x324: the behaviour table (vt+0x104 sets it; the player's until then)
    const zd_BehaviourTable& behaviourTable() const { return *table_; }
    // 0x10255190: a behaviour of `id` (a slot of the table) may start (0x1025DA60); false without one
    bool canDo(i32 id, bool force) const;
    bool isRunning(i32 id) const { return behaviours_.isRunning(id); }             // 0x1025DA10
    // 0x10253F60: `b` started, not resumable (its actor set, vt+0x30); deleted, `h` null, without a
    // table slot
    void startDirect(zd_BehaviourHandle& h, std::unique_ptr<zd_Behaviour> b);
    // 0x10253DA0: a behaviour of `id` started resumable. The caller's object goes through its
    // serialize into a fresh one from the table's factory (none of the player's carry data that
    // way), so it's made from the table here.
    void startResumable(zd_BehaviourHandle& h, i32 id);
    // 0x10253DA0 with a configured behaviour (the brain's): serialized (vt+4) into a fresh one of
    // its id from the table's factory. The classes' serializes carry what their configuration sets
    // (the action, generic, sound and flags, the duration and mode, the command, the variant), and
    // their constructors the rest, so `b` itself is scheduled here; dropped without a slot.
    void startResumable(zd_BehaviourHandle& h, std::unique_ptr<zd_Behaviour> b);

    // --- Where it is (the path following's and the interactions' tests) ---
    // vt+0xE8 (0x10256320): the actor's and the puppet's positions within `tolerance` of `pos`,
    // what's along `up` left out
    bool reached(core::Vec3 pos, core::Vec3 up, f32 tolerance) const;
    // 0x102564B0: reached `cur` (vt+0xE8), on a path from `prev` to `next`: also when there's no
    // way in, or the actor is already past `cur`
    bool reachedOnPath(core::Vec3 prev, core::Vec3 cur, core::Vec3 next, core::Vec3 up, f32 tolerance) const;
    // vt+0xEC (0x102566B0): the actor's and the puppet's sights within `angle` of `dir`
    bool facing(core::Vec3 dir, f32 angle) const;

    // --- The path finding (docs/gameplay/zombies.md 6.1, 6.3) ---
    // +0x218 m_PathFindRecomputeCoef (a curve, null without one)
    zd_MTH_tt_Curve* pathFindRecomputeCoef() const { return pathFindRecomputeCoef_; }
    // +0x220 m_PathFindLayer: the navmesh layer of its path requests
    u8 pathFindLayer() const { return u8(pathFindLayer_); }
    // +0x224 m_IsAlwaysLookingAtTarget: a path's sight toward the target entity
    bool alwaysLookingAtTarget() const { return alwaysLookingAtTarget_; }
    void alwaysLookingAtTargetSet(bool on) { alwaysLookingAtTarget_ = on; }
    // vt+0xF0 (0x10255110): the navlink types its paths may take, the list +0x284's OR
    virtual u32 pathLinkTypes() const;
    // vt+0xF4 (0x102550E0): the navmesh area mask, the byte list +0x294's OR
    u8 pathAreaMask() const;
    // 0x10255390: crossing a link (+0x2C6), and with `both` also +0x2C7
    bool crossing(bool both) const { return crossing_[0] && (!both || crossing_[1]); }
    // 0x102559D0: +0x2C6 and +0x2C7
    void crossingSet(bool a, bool b) {
        crossing_[0] = a;
        crossing_[1] = b;
    }
    // vt+0x70 (0x10053A50): the puppet's velocity (its vt+0xB0); zero without one
    core::Vec3 velocity() const;
    // vt+0x17C: something in the way (BunnyActor's 0x100974B0, through its puppet): `walls` the
    // obstacle avoidance's two rays both hit (and, with `strict`, a wall report faces the sight),
    // `actors` an actor nearer than its immediate distance (and, with `strict`, the soft collision
    // pushed); false for the others
    virtual bool blocked(bool walls, bool actors, bool strict) const {
        (void)walls, (void)actors, (void)strict;
        return false;
    }

    // 0x10253210's death part (the Entity's update while +0x2F8, which the zombie's constructor
    // sets): dead (vt+0x114) with a table slot 2 whose channels the manager's mask holds, not
    // running and allowed (0x1025DA60, forced): the time dead (+0x2F4) to 0, behaviour 2 started
    // directly from the table (0x1019AF50, 0x10253F60) and its handle let go, then vt+0x1C4
    // (nothing for the zombie). [I] Already dying: the time dead (vt+0x188), the death's duration
    // (vt+0x18C) and the decay (behaviour 3, vt+0x19C) or the cadaver kept (vt+0x178) aren't
    // mirrored: a body stays
    void deathCheck(f32 dt);

    // vt+0xB0 (0x10255A20): the puppet placed at the actor (0x1025C910); with `full`, the
    // behaviours of channel 2 killed (0x1025DB70); the fall's reference at the actor's height
    // (+0x304)
    void puppetPlace(bool full, bool still, bool cut) override;
    f32 fallReference() const { return fallReference_; }  // +0x304

protected:
    // The reset's part (0x10256AC0, after the Entity's 0x1025CE00): the maximum health from
    // m_Health (+0x2C0), the fall's reference (+0x304) 0
    void actorReset();

    // vt+0x104's part (the player's 0x100E00A0, the zombie's 0x10097960): the table (+0x324) and
    // the manager's channel mask (0x1025DE10)
    void behavioursInit(const zd_BehaviourTable& table, u32 mask);

    zd_BehaviourManager behaviours_;  // +0x320
    const zd_BehaviourTable* table_;  // +0x324
    zd_MTH_tt_Curve* pathFindRecomputeCoef_ = nullptr;  // +0x218
    i32 pathFindLayer_ = 0;                // +0x220
    bool alwaysLookingAtTarget_ = false;   // +0x224
    std::vector<u32> pathLinkTypes_;       // +0x284 (data), +0x288 (count)
    std::vector<u8> pathAreaMasks_;        // +0x294 (data), +0x298 (count)
    bool crossing_[2] = {false, false};    // +0x2C6, +0x2C7
    f32 health_ = 0;                  // +0x1B4 m_Health
    f32 headHealth_ = 0;              // +0x1B8 m_HeadHealth
    bool useHeadHealth_ = false;      // +0x1BC m_UseHeadHealth
    f32 maxHealth_ = 0;               // +0x2C0
    f32 fallReference_ = 0;           // +0x304: the object's height when last on the ground or rising
    f32 deathTime_ = 0;               // +0x2F4: the time dead
};

}  // namespace rabbids
