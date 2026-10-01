#pragma once

#include <memory>

#include "rabbids/behaviour_manager.h"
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

    // --- The behaviours (+0x320; docs/player.md, Behaviours) ---
    const zd_BehaviourManager& behaviours() const { return behaviours_; }
    bool canDo(i32 id, bool force) const { return behaviours_.canDo(id, force); }  // 0x10255190
    bool isRunning(i32 id) const { return behaviours_.isRunning(id); }             // 0x1025DA10
    // 0x10253F60: `b` started, not resumable (its actor set, vt+0x30); deleted, `h` null, without a
    // table slot
    void startDirect(zd_BehaviourHandle& h, std::unique_ptr<zd_Behaviour> b);
    // 0x10253DA0: a behaviour of `id` started resumable. The caller's object goes through its
    // serialize into a fresh one from the table's factory (none of the player's carry data that
    // way), so it's made from the table here.
    void startResumable(zd_BehaviourHandle& h, i32 id);

    // vt+0xB0 (0x10255A20): the puppet placed at the actor (0x1025C910); with `full`, the
    // behaviours of channel 2 killed (0x1025DB70); the fall's reference at the actor's height
    // (+0x304)
    void puppetPlace(bool full, bool still, bool cut) override;
    f32 fallReference() const { return fallReference_; }  // +0x304

protected:
    // The reset's part (0x10256AC0, after the Entity's 0x1025CE00): the maximum health from
    // m_Health (+0x2C0), the fall's reference (+0x304) 0
    void actorReset();

    zd_BehaviourManager behaviours_;  // +0x320
    f32 health_ = 0;                  // +0x1B4 m_Health
    f32 headHealth_ = 0;              // +0x1B8 m_HeadHealth
    bool useHeadHealth_ = false;      // +0x1BC m_UseHeadHealth
    f32 maxHealth_ = 0;               // +0x2C0
    f32 fallReference_ = 0;           // +0x304: the object's height when last on the ground or rising
};

}  // namespace rabbids
