#pragma once

#include <memory>
#include <vector>

#include "Rabbids/Behaviours/BehaviourManager.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Weapons/DamageInfo.h"

// rabbids::Actor (hash 0xF3DCCF95, size 0x378, registration 0x10256C30, constructor 0x10256C10;
// base rabbids::Entity): an entity that moves through behaviours, the player's (rabbids::
// PlayableActor) and the zombies' (through rabbids::ActorDetector, rabbids::BunnyActor). It holds the
// health (m_Health +0x1B4, its maximum +0x2C0), the controller (+0x2F0: the machine that starts
// the behaviours; the player's is Rabbids/Player/PlayerController/PlayerController.h), the behaviour manager (+0x320) and
// its table (+0x324), the fall's reference height (+0x304) and the damage: the pafs it receives
// (Rabbids/Weapons/DamageInfo.h), queued and dispatched by its update, and the combo meter its hits are graded
// with (ActorDamage.cpp). Its reflected fields are the damage's (the headshot, the combo, the
// explosions, the burn), the death's (m_DeathDuration, m_DecayDuration, m_KeepCadaver) and the
// path finding's (m_PathFindLayer, m_PathFindRecomputeCoef): what's mirrored reads them where it
// uses them. docs/player.md, The actor's behaviours; docs/gameplay/zombies.md 2.1;
// docs/gameplay/melee.md 5.
// The source is in Actor.cpp (the behaviours, the health, the path tests, the ground
// material check) and ActorDamage.cpp (the damage). Was: actor.h / actor.cpp, actor_ground_material.cpp.
namespace Rabbids {

// What a hit's enter hands the actor's reaction (vt+0x140) and gets back (0x10260650's locals):
// the combo's severity, dead or knocked down, the headshot, a cut, the bone, the armour, the
// attacker in front, the fall; the generic action to play, the sound item and its switch.
struct HitReaction {
    i32 level = 0;
    bool dead = false;
    bool headshot = false;
    bool cut = false;
    u32 bone = 0;
    bool armour = false;
    bool front = true;
    i32 fall = 0;
    i32 generic = -1;         // out
    i32 sound = -1;           // out
    i32 switchValue = -1;     // out
    i32 switchVariable = -1;  // out: −1 plays without a switch (vt+0x98), else vt+0x94
};

class Actor : public Entity {
public:
    Actor(const reflx::View& values, const char* className);

    // vt+0xAC (0x100DF6B0): itself
    Entity* actorGet() override { return this; }

    // --- Health ---
    // +0x1B4 m_Health: the reflected value, then the health (vt+0xE0 writes it)
    f32 health() const { return m_Health; }

    // 0x10255200: the health, the head's (+0x1B8) with `head` and m_UseHeadHealth
    f32 healthOf(bool head) const { return head && m_UseHeadHealth ? m_HeadHealth : m_Health; }

    // +0x2C0: the maximum, m_Health as the reset (0x10256AC0) found it (0x10255240)
    f32 maxHealth() const { return maxHealth_; }

    // vt+0xE0 (0x10255280): the health set (head health +0x1B8 with `head` and m_UseHeadHealth),
    // at least 0. With a playable actor (vt+0x12C) first: in a protected state (0x101242B0) not
    // below the current value, else at least 1 with the game flow's +0x106C; with `notify`, the
    // hurt feedback (0x102558A0: the pad's m_Rumble_Hit). The Universe's m_CheatMode_God / _Buddha
    // (+0x106B, +0x106C) are off in retail; ZD_CHEATS and the developer menus set them (docs/debug_features.md).
    virtual void healthSet(f32 value, bool head, bool notify);

    // 0x1019A350: alive (+0x1B4 > 0)
    bool alive() const { return m_Health > 0.0f; }

    // vt+0x180 (0x10254C40): with m_UseHeadHealth, the head's health above 0 and +0x2C4: its body's
    // health at 0 but not dead for good (false for the campaign's zombies, m_UseHeadHealth 0)
    bool reviving() const { return m_UseHeadHealth && 0.0f < m_HeadHealth && revive_; }
    void reviveSet(bool on) { revive_ = on; }  // +0x2C4

    // +0x310 (0 from the constructor 0x10252AC0 and the reset 0x10256AC0): under a water curtain, in
    // one of the enemy manager's list-7 zones (its update 0x10292D70, 0x10291840): a zombie's
    // CharacterVFX copies its curtain effects on it (0x1026AC20), the player's the third-person
    // puppet's FX item 2 (0x100E5300's end, PlayableActor::waterCurtainUpdate)
    bool underWaterCurtain() const { return underWaterCurtain_; }
    void underWaterCurtainSet(bool on) { underWaterCurtain_ = on; }

    // vt+0x114 (0x1006D5A0): dead, the health or the head's at 0 (the player's: 0x100E2810)
    virtual bool dead() const { return healthOf(false) == 0.0f || healthOf(true) == 0.0f; }

    // --- The corpse (ActorDamage.cpp; docs/formats/motion.md 5.3, docs/gameplay/zombies.md 5.9) ---
    // +0x2F4: the time dead, 0 at the death's start, counted by the update while vt+0x188
    f32 timeDead() const { return timeDead_; }

    // vt+0x170 (0x1006D3B0): m_DeathDuration (+0x228)
    f32 deathDuration() const { return m_DeathDuration; }
    void deathDurationSet(f32 duration) { m_DeathDuration = duration; }  // (the jammer's finished death: 0)

    // vt+0x184 (0x10254C80: true; BunnyActor's 0x10095CC0): the death's time may run
    virtual bool deathClockOn() const { return true; }

    // vt+0x188 (0x10254E90): vt+0x184 and not m_KeepCadaver (+0x234) (BunnyActor's 0x10096010
    // adds the previous survivor's killed/empty-loot gate)
    virtual bool deathCounting() const { return deathClockOn() && !m_KeepCadaver; }

    // +0x234 m_KeepCadaver: the body stays (the items' drop counts it, 0x102C9F40)
    bool keepCadaver() const { return m_KeepCadaver; }

    // vt+0x18C (0x10254EC0): the death over: m_DeathDuration (vt+0x170) not negative and within
    // the time dead (the enemy manager then takes the zombie as a cadaver)
    bool deathOver() const { return 0.0f <= deathDuration() && deathDuration() <= timeDead_; }

    // 0x10254C00: m_AutoDeathTimer (+0x22C) not negative and within the time dead
    bool autoDeathOver() const { return 0.0f <= m_AutoDeathTimer && m_AutoDeathTimer <= timeDead_; }

    // 0x10254CB0 / 0x10254C30: +0x2C5, released by the enemy manager's cadaver list (past
    // ms_MaxCadaverCount): the decay's start test (vt+0x19C) reads it
    void releasedSet(bool on) { released_ = on; }
    bool released() const { return released_; }
    virtual bool decayAllowed() const { return released_; } // vt+0x19C, 0x10254C30
    virtual void decayStart() {} // vt+0x1B8, Actor: empty
    virtual void decayUpdate() {} // vt+0x1BC, Actor/BunnyActor: empty
    void decayEnd(); // vt+0x1C0, 0x1006D370

    // vt+0x1A0 (0x10254CC0; BunnyActor's 0x10095FD0), each frame from the enemy manager's cadaver
    // list: the corpse made cheap (its puppet object's applied modifiers other than the MTNs off,
    // their ranks kept, +0x2D0) or not (them on again); not cheap and not fully ragdolled, the
    // puppet laid down (category 2), +0x284 and the ragdoll's 0x35; the puppet's ragdoll state
    // (0x10275F30); +0x2C8
    virtual void corpseSet(bool cheap);
    bool cheap() const { return cheap_; }  // +0x2C8

    // 0x10254F20: a corpse may go cheap: cheap already or at rest (vt+0x74: its puppet's vt+0xB4,
    // still without one), no paf queued (+0x350), its death its only behaviour (0x1025DA00 is 1
    // and 0x1025DA10(2)), and its puppet quiet (vt+0x158)
    bool cheapAllowed() const;

    // --- The behaviours (+0x320; docs/player.md, Behaviours) ---
    const BehaviourManager& behaviours() const { return behaviours_; }
    BehaviourManager& behavioursMutable() { return behaviours_; }

    // +0x324: the behaviour table (vt+0x104 sets it; the player's until then)
    const BehaviourTable& behaviourTable() const { return *table_; }

    // 0x10255190: a behaviour of `id` (a slot of the table) may start (0x1025DA60); false without one
    bool canDo(i32 id, bool force) const;
    bool isRunning(i32 id) const { return behaviours_.isRunning(id); }             // 0x1025DA10

    // 0x10253F60: `behaviour` started, not resumable (its actor set, vt+0x30); deleted, `handle` null, without a
    // table slot
    void startDirect(BehaviourHandle& handle, std::unique_ptr<Behaviour> behaviour);

    // 0x10253DA0: a behaviour of `id` started resumable. The caller's object goes through its
    // serialize into a fresh one from the table's factory (none of the player's carry data that
    // way), so it's made from the table here.
    void startResumable(BehaviourHandle& handle, i32 id);

    // 0x10253DA0 with a configured behaviour (the brain's): serialized (vt+4) into a fresh one of
    // its id from the table's factory. The classes' serializes carry what their configuration sets
    // (the action, generic, sound and flags, the duration and mode, the command, the variant), and
    // their constructors the rest, so `behaviour` itself is scheduled here; dropped without a slot.
    void startResumable(BehaviourHandle& handle, std::unique_ptr<Behaviour> behaviour);

    // --- Where it is (the path following's and the interactions' tests) ---
    // vt+0xE8 (0x10256320): the actor's and the puppet's positions within `tolerance` of `pos`,
    // what's along `up` left out
    bool reached(Gear::Vec3 pos, Gear::Vec3 up, f32 tolerance) const;

    // 0x102564B0: reached `cur` (vt+0xE8), on a path from `prev` to `next`: also when there's no
    // way in, or the actor is already past `cur`
    bool reachedOnPath(Gear::Vec3 prev, Gear::Vec3 cur, Gear::Vec3 next, Gear::Vec3 up, f32 tolerance) const;

    // vt+0xEC (0x102566B0): the actor's and the puppet's sights within `angle` of `dir`
    bool facing(Gear::Vec3 dir, f32 angle) const;

    // --- The path finding (docs/gameplay/zombies.md 6.1, 6.3) ---
    // +0x218 m_PathFindRecomputeCoef (a curve, null without one)
    MathCurve* pathFindRecomputeCoef() const { return pathFindRecomputeCoef_; }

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
    void crossingSet(bool first, bool second) {
        crossing_[0] = first;
        crossing_[1] = second;
    }

    // vt+0x70 (0x10053A50): the puppet's velocity (its vt+0xB0); zero without one
    Gear::Vec3 velocity() const;

    // vt+0x17C: something in the way (BunnyActor's 0x100974B0, through its puppet): `walls` the
    // obstacle avoidance's two rays both hit (and, with `strict`, a wall report faces the sight),
    // `actors` an actor nearer than its immediate distance (and, with `strict`, the soft collision
    // pushed); false for the others
    virtual bool blocked(bool walls, bool actors, bool strict) const {
        (void)walls, (void)actors, (void)strict;
        return false;
    }

    // 0x1025DE10 on the manager (the aim's 0x100DC1F0 sets and clears channel 0x40)
    void behaviourMaskSet(u32 mask) { behaviours_.maskSet(mask); }

    // vt+0xB0 (0x10255A20): the puppet placed at the actor (0x1025C910); with `full`, the
    // behaviours of channel 2 killed (0x1025DB70); the fall's reference at the actor's height
    // (+0x304)
    void puppetPlace(bool full, bool still, bool cut) override;
    f32 fallReference() const { return fallReference_; }  // +0x304

    // --- Damage (ActorDamage.cpp; docs/gameplay/melee.md 5) ---
    // vt+0x110 (0x10254000): a paf queued for the next update (+0x34C): with damage over 0.0001
    // its direction and position weighted by it; one of the same type already queued this frame
    // takes its sums (direction, damage, impulse, position) and its first record instead
    void pafQueue(const DamageInfo& paf);

    // vt+0x160: a paf from the queue (the base: the dispatch by type, 0x10255510; the player's
    // 0x100E16D0, the detector's 0x10258810, the zombie's 0x10097F20)
    virtual void pafReceive(const DamageInfo& paf) { pafDispatch(paf); }

    // vt+0x120 (0x10254630): the hit behaviour for a paf of the hit types (7 standing and alive, 8
    // dead or not standing, 9 ragdolled), made from the table or the class's default; the dispatch
    // starts it directly. Null when the table has none mirrored.
    virtual std::unique_ptr<Behaviour> hitBehaviour(const DamageInfo& paf);

    // vt+0x15C (0x1006DC40): killed by a paf of that type (+0x358)
    virtual void killed(u32 type) { killedBy_ = type; }

    // vt+0x164 (the player's 0x10005B70: nothing; the zombie's 0x10097F00): the damage an
    // attacker did
    virtual void damageDone(Actor* attacker, f32 damage, bool killed) { (void)attacker, (void)damage, (void)killed; }

    // vt+0x168: the largest queued PAF damage, once after a nonempty dispatch batch.
    // The player's 0x1019F8A0 is empty; BunnyActor's 0x100974E0 retires a former survivor's body.
    virtual void pafBatchEnd(f32 damage) { (void)damage; }

    // vt+0x140: the reaction a hit plays (the player's 0x100DF5C0: generic 0x80000, no sound; the
    // zombie's 0x10096850)
    virtual void hitAction(const DamageInfo& paf, HitReaction& reaction) {
        (void)paf;
        reaction.generic = -1;
        reaction.sound = -1;
    }

    // vt+0x144: the generic action a dead hit turns into (the player's 0x100F69D0: -1; the
    // zombie's 0x100967A0: 0x100011)
    virtual i32 deathGeneric() const { return -1; }

    // vt+0x1A8: the death's start (behaviour 2's enter; the player's 0x100DD790)
    virtual void deathStart() {}

    // +0x2DC delegates, 0x102378E0 / 0x10255A60; vt+0x1B0 (0x10254210) invokes a copy then clears.
    using DeathCallback = void (*)(ai::Model*);
    void deathCallbackAdd(ai::Model* owner, DeathCallback callback);
    void deathCallbackRemove(ai::Model* owner, DeathCallback callback);
    void deathCallbacksRun();

    // vt+0x1AC: the dead update, every frame of the death behaviour (0x10262D80; the player's
    // 0x100DDCC0). [I] The zombie's isn't mirrored
    virtual void deadUpdate(f32 dt) { (void)dt; }

    // 0x1019AF50: the death behaviour (2) the update starts once the actor is dead: the table's,
    // else the default (vtable 0x1031A388)
    virtual std::unique_ptr<Behaviour> deathBehaviour();

    // 0x10254900: the combo meter's level for a hit of `damage` (1 light, 2 medium, 3 heavy:
    // above m_DamageCombo_MediumHitThreshold / _HeavyHitThreshold, or `fatal`); the hits counted at
    // the level held, a level up past m_DamageCombo_*HitNumber of them, `down` set when the heavy
    // level overflows; `animate` kept only while the no-animation timer is out (or `down`); the
    // combo and no-animation timers set by the level
    i32 comboGrade(f32 damage, bool fatal, bool& down, bool& animate);

    // The combo meter's state (+0x35C timer, +0x360 no-animation timer, +0x364 count, +0x368 level)
    f32 comboTime() const { return comboTime_; }
    f32 noAnimTime() const { return noAnimTime_; }
    u32 comboCount() const { return comboCount_; }
    i32 comboLevel() const { return comboLevel_; }
    f32 headshotMultiplier() const { return m_Damage_HeadshotMultiplier; }  // +0x1C0 m_Damage_HeadshotMultiplier
    f32 legFallProbability() const { return m_DamageHitLegFallProbability; }  // +0x1D0 m_DamageHitLegFallProbability
    u32 killedBy() const { return killedBy_; }                       // +0x358

    // The explosions' (ActorDamage.cpp; docs/gameplay/zombie_types.md 6.4). 0x10254B90: thrown
    // (killed) when `damage` passes a draw of the table between m_DamageExplosion_
    // EjectionThresholdMin and Max; 0x10254A90: the limbs it cuts, `damage` over a draw between
    // m_DamageExplosion_DismemberedLimbThresholdMin and Max, rounded half away from 0 (none for a
    // draw at most 0.0001); 0x10254B40: set on fire, a draw of the generator below
    // m_DamageExplosion_BurningProbability
    bool explosionEjects(f32 damage) const;
    i32 explosionLimbs(f32 damage) const;
    bool burnDraw() const;
    virtual void burnStart(const DamageInfo& paf, bool quiet); // vt+0x118, 0x102543F0
    f32 burnDuration() const { return m_BurnDuration; }
    f32 burnDurationAfterDeath() const { return m_BurnDurationAfterDeath; }
    f32 burnDamageTimer() const { return m_BurnDamageTimer; }
    f32 burnDamageAmount() const { return m_BurnDamageAmount; }
    bool pafThisFrame() const { return pafFrame_; }  // +0x308, tested by 0x100ADD30

    // +0x2B8: the game material under the actor (-1 for none), the player's noise by its surface
    i32 groundMaterial() const { return gmatDown_; }

protected:
    // The reset's part (0x10256AC0, after the Entity's 0x1025CE00): the maximum health from
    // m_Health (+0x2C0), the fall's reference (+0x304) 0
    void actorReset();

    // The Entity's update as the actors run it (0x10253210, from their vt+0x48): the Entity's own
    // (0x1025B790); while the actor takes damage (+0x2F8), the queued pafs dispatched and the
    // death started; the combo's timers counted down. The ground material's samples (0x10255B50,
    // m_GMat_Check) run first; [I] the electrified handle +0x318 isn't mirrored; nor are the effects'
    // timers (0x10255AC0, the six records +0x330..+0x344): their only writer, 0x10253D10 (called by
    // 0x100BBE10, GenericEnemy_Actor's update, m_AI_Type 4), belongs to a class no shipped object
    // instances (OT-1225, B); falls follow in fallUpdate
    void actorUpdate(f32 dt);

    // 0x10255B50 (Actor.cpp, docs/gameplay/zombies.md 5.10): with m_GMat_Check
    // (+0x274), the game material above, under and against the actor sampled on their own timers
    // (+0x2A4, +0x2A0, +0x2A8) and, for one with a damage record (the GMatManager's m_Materials), the
    // damage to this kind of actor (+0x2AC) sent as a paf of type 0x4000 (0x10254FF0)
    void groundMaterialUpdate(f32 dt);

    // 0x10254FF0: the damage (+0x2AC) a sample found sent as a paf of type 0x4000 from the entity of
    // the object it hit, to the actor's puppet's rank-0 modifier
    void surfaceDamage(OBJ* hitObject);
    void fallUpdate(f32 dt);  // 0x1025395C: airborne/landing behaviours and reference height

    // 0x10255510: a paf by its type: 0x1000 (an explosion) behaviour 0xF, 0x80000 a kill that
    // takes the actor away (vt+0x1A4, the entity manager's destroy list), 0x100 / 0x8000 / 0x2000
    // / 0x100000 / 0x20000 / 0x10000 the hit behaviour (vt+0x120), started directly, 0x4000 (a
    // surface's damage, groundMaterialUpdate) behaviour 0xD (vt+0x124, 0x10254890). [I] 0x400 and
    // 0x40000 aren't mirrored; 0x200 also starts the burn through vt+0x118.
    void pafDispatch(const DamageInfo& paf);

    // vt+0xB8 (0x102553C0): Callback_Paf registered on the puppet's rank-0 modifier (and slib::ai
    // vt+0x140 with the puppet's object: [I] not mirrored); vt+0xBC (0x10255420): taken out
    void activated() override;
    void deactivated() override;

    // vt+0xC8 (0x10255460; the zombies' too): with an old puppet, Callback_Paf's record taken out of
    // the puppet's rank-0 modifier (+0xBC, already the new one: the old one keeps its record,
    // docs/known-bugs.md #114), then, while active (+0x1A0), registered there; then Entity's
    void puppetChanged(Puppet* old) override;

    // vt+0x104's part (the player's 0x100E00A0, the zombie's 0x10097960): the table (+0x324) and
    // the manager's channel mask (0x1025DE10)
    void behavioursInit(const BehaviourTable& table, u32 mask);

    // The special zombies' tuning (BunnyActor 0x100994A0, docs/gameplay/zombie_types.md): the
    // headshot multiplier (+0x1C0) and the jammer's combo thresholds ×3 (+0x1D4..+0x1DC)
    void headshotMultiplierSet(f32 multiplier) { m_Damage_HeadshotMultiplier = multiplier; }
    void comboThresholdsScale(f32 factor) {
        for (f32& threshold : comboThreshold_) threshold = threshold * factor;
    }

    BehaviourManager behaviours_;  // +0x320
    const BehaviourTable* table_;  // +0x324
    MathCurve* pathFindRecomputeCoef_ = nullptr;  // +0x218
    i32 pathFindLayer_ = 0;                // +0x220
    bool alwaysLookingAtTarget_ = false;   // +0x224
    std::vector<u32> pathLinkTypes_;       // +0x284 (data), +0x288 (count)
    std::vector<u8> pathAreaMasks_;        // +0x294 (data), +0x298 (count)
    bool crossing_[2] = {false, false};    // +0x2C6, +0x2C7
    f32 m_Health = 0;                  // +0x1B4 m_Health
    f32 m_HeadHealth = 0;              // +0x1B8 m_HeadHealth
    bool m_UseHeadHealth = false;      // +0x1BC m_UseHeadHealth
    bool revive_ = false;             // +0x2C4: the zombie's reset sets it, its finishing blow clears it
    f32 maxHealth_ = 0;               // +0x2C0
    f32 ignoreImpactDuration_ = 0;   // +0x278 IGNORE_IMPACT_TIMER
    f32 minFallSpeed_ = 0;            // +0x27C MIN_FALL_SPEED
    f32 ignoreImpactTimer_ = 0;       // +0x300
    f32 fallReference_ = 0;           // +0x304: the object's height when last on the ground or rising

    // +0x2F8: the constructors of the player (0x100DA147) and the zombie (0x10093625) set it
    bool damageable_ = false;
    bool m_KeepCadaver = false;        // +0x234 m_KeepCadaver (the zombies' tuning sets it too)

    // Behaviour 10; the armoured zombie's take overrides duration and damage.
    BehaviourHandle burn_;        // +0x314
    struct DeathDelegate {
        ai::Model* owner;
        DeathCallback callback;
    };

    std::vector<DeathDelegate> deathCallbacks_;
    f32 m_BurnDurationAfterDeath = 0; // +0x23C m_BurnDurationAfterDeath
    f32 m_BurnDamageTimer = 0;        // +0x244 m_BurnDamageTimer
    f32 m_BurnDuration = 0;            // +0x238 m_BurnDuration
    f32 m_BurnDamageAmount = 0;        // +0x240 m_BurnDamageAmount

private:
    // Callback_Paf (0x102529E0 -> 0x102542A0): +0x32D, the paf queued (vt+0x110); vt+0x1A0(0)
    // when +0x2C8
    static void callbackPaf(ai::Model* instance, const DamageInfo& paf);

    // 0x10253210's dispatch: the queue sorted by damage (0x1006C1A0 with 0x102554F0), each paf's
    // direction normalised (else the sight reversed), its damage × m_DamageCoefFromDotDir
    // (dot(−dir, sight)), its position divided back by the damage, vt+0x160; then vt+0x168 with
    // the frame's largest damage
    void pafsDispatch();

    // The reflected damage fields (0x10256C30)
    f32 m_Damage_HeadshotMultiplier = 0;                 // +0x1C0 m_Damage_HeadshotMultiplier
    f32 m_DamageHitLegFallProbability = 0;                 // +0x1D0 m_DamageHitLegFallProbability
    MathCurve* m_DamageCoefFromDotDir = nullptr;  // +0x1C8 m_DamageCoefFromDotDir
    f32 comboThreshold_[3] = {};                 // +0x1D4 m_DamageCombo_{Light,Medium,Heavy}HitThreshold
    u32 comboNumber_[3] = {};                    // +0x1E0 m_DamageCombo_*HitNumber
    f32 comboTimer_[3] = {};                     // +0x1EC m_DamageCombo_*HitTimer
    f32 comboNoAnimTimer_[3] = {};               // +0x1F8 m_DamageCombo_*HitNoAnimTimer
    f32 m_DeathDuration = 0;                      // +0x228 m_DeathDuration
    f32 m_AutoDeathTimer = 0;                     // +0x22C m_AutoDeathTimer
    f32 m_DamageExplosion_EjectionThresholdMin[2] = {};  // +0x204 / +0x208 m_DamageExplosion_EjectionThresholdMin / Max
    f32 m_DamageExplosion_DismemberedLimbThresholdMin[2] =
        {};  // +0x20C / +0x210 m_DamageExplosion_DismemberedLimbThresholdMin / Max
    f32 m_DamageExplosion_BurningProbability = 0;  // +0x214 m_DamageExplosion_BurningProbability

    // The ground material (0x10255B50; the constructor 0x10252AC0 sets the timers to 1 s and the
    // materials to -1): m_GMat_Check (+0x274), the samples' timers and what they found
    bool m_GMat_Check = false;  // +0x274 m_GMat_Check
    f32 gmatDownTimer_ = 1;  // +0x2A0: the ray down
    f32 gmatUpTimer_ = 1;  // +0x2A4: the ray up
    f32 gmatContactTimer_ = 1;  // +0x2A8: the DYN's wall contact
    f32 gmatDamage_ = 0;  // +0x2AC: the last record's damage to this kind of actor
    i32 gmatUp_ = -1;  // +0x2B0
    i32 gmatContact_ = -1;  // +0x2B4
    i32 gmatDown_ = -1;  // +0x2B8: the surface under the actor (the player's noise)

    // State
    f32 timeDead_ = 0;  // +0x2F4
    bool released_ = false;  // +0x2C5
    bool cheap_ = false;  // +0x2C8
    std::vector<i64> frozen_;  // +0x2D0 (count +0x2D4): the ranks a cheap corpse switched off
    std::vector<DamageInfo> pafs_;  // +0x34C (count +0x350)
    bool pafFrame_ = false;  // +0x308: a paf was dispatched this frame
    f32 pafMax_ = 0;  // +0x30C: its largest damage
    bool underWaterCurtain_ = false;  // +0x310
    bool pafReceived_ = false;  // +0x32D
    u32 killedBy_ = 0;  // +0x358 (vt+0x15C)
    f32 comboTime_ = 0;  // +0x35C
    f32 noAnimTime_ = 0;  // +0x360
    u32 comboCount_ = 0;  // +0x364
    i32 comboLevel_ = 0;  // +0x368
};

}  // namespace Rabbids
