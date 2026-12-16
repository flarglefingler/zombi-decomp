#pragma once

#include "Rabbids/UserInterface/DialogManager.h"
#include <memory>
#include <vector>

#include "Rabbids/Entity/ActorDetector.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Gameplay/MiniMapElements.h"

// rabbids::BunnyActor (Zombie_Actor.obj's AI, Zombie_Actor.reflx; hash 0xDDE20F06, size 0xEF8,
// registration 0x1009BF30, constructor 0x100933C0, vtable 0x10324760; base rabbids::ActorDetector):
// a zombie's actor, the brain over its body (rabbids::BunnyPuppet). A spawner makes it (rabbids::
// AI_Spawner_Template) and hands it its tuning (0x100994A0).
//
// Mirrored: its life cycle (the reset with its rank 30 and its health, the init with the zombies'
// behaviour table, the start with its controller, the enemy manager's registration and its start
// behaviour), its frame (vt+0x48: the speed category's draw, the sleeper switch, the rage; the
// Entity's update and the detector; vt+0x4C: the controller's tick and the behaviours; vt+0x50:
// the command's resolution), the scripted phases, what its brain reads of it
// (Rabbids/Bunnies/BunnyController/BunnyController.h), its hits and the finishing blow's callback
// (docs/gameplay/melee.md 5.3, 6), the special types' tuning (BunnyActorSpecials.cpp,
// docs/gameplay/zombie_types.md; their own parts: deviations.md T65), its loot and serum callbacks
// and the auto-injector's roll (BunnyActorLoot.cpp), the deactivation that takes a dead zombie out
// (BunnyActor.cpp) and its reset's every clear.
//
// Every offset of the class (0x468..0xEF8) is in docs/gameplay/zombie_actor_fields.md, with who
// reads it; what isn't mirrored there is unreachable in the shipped data (the former survivor's
// name tag is mirrored, BunnyActorDamage.cpp), docs/deviations.md T32, T65.
// Was: BunnyActor.h (unchanged name; wave 4.2). Specified by docs/gameplay/zombies.md 2, 4.
namespace physics {
class Joint;
}

namespace Rabbids {

class BunnyController;
class BaseEnemy_Puppet;
class BehaviourHitReaction;
class InteractiveCallback;
class AI_InteractiveObjectCallback;
class PlayableActor;
class HudElement;
struct Player;

// A scripted phase (m_ScriptPhases' 0xB0-byte entries, registration 0x1009E1B0; ours: the struct's
// name isn't known): where to go and how fast, the stance, the wait animations to pick from, the
// end's trigger, the cut on a hit, the ragdoll.
struct ScriptPhase {
    OBJRef* destination = nullptr;     // +0 m_Move_DestObj
    i32 stance = -1;                   // +8 m_stance
    f32 speed = 0;                     // +0xC m_Move_Speed
    std::vector<i32> waitAnims;        // +0x10 m_Wait_Anim
    bool checkAtDestination = false;   // +0x20 m_Trigger_CheckAtDestination
    ai::Trigger trigger;               // +0x28 m_Trigger_ToCheck (method at +0x50)
    bool cutAnimOnHit = false;         // +0xA8 m_Phase_CutAnimOnHit
    bool ragdoll = false;              // +0xA9 m_Ragdoll
};

class BunnyActor final : public ActorDetector {
public:
    static constexpr const char* kClassName = "rabbids::BunnyActor";
    static constexpr i32 kDeathGenericAction = 0x100011;  // the generic action of its death (vt+0x144, 0x100967A0)

    explicit BunnyActor(const reflx::View& values);
    ~BunnyActor() override;

    // vt+0x10 (0x1009B940): the ActorDetector's reset (0x10259420 -> the Actor's 0x10256AC0 -> the
    // Entity's 0x1025CE00: its ranks 30, vt+0xC4 = 0x100A09B0), its own state (the special types'
    // flags and clocks, the jammer's, the screamer's, the spitter's, the explosive's, the armour's,
    // the doctor's, the rage, the sleeper, the pushed list, the sonar entry, the rope's references,
    // the phases' loop mode; +0xE54 = 1, +0xD2C = 1: BunnyActor.cpp), then the health: the maximum
    // (+0x2C0) × m_Health_EasyCoef in Easy, × m_Health_SurvivorCoef in Survivor (the profile's
    // bytes +0xAFD / +0xAFE, 0x101BD080 / 0x101BD280), else × 1 (vt+0xE0; healthCoefficient). The
    // DLL runs it when the object is made, before the spawner's take (0x100994A0), and when a world
    // is reinitialised; `ZOMBI --headless --zreset` runs it on a live zombie (tools)
    void reset() override;

    // vt+0x14 (0x102562C0, the Actor's): the Entity's init (0x1025CAA0), vt+0x104 (0x10097960: the
    // zombies' table, mask 0xBF), +0x2B0..+0x2B8 = −1
    void init() override;

    // vt+0x18 (0x1009B4D0)
    void start() override;

    // 0x100994A0: the spawner's tuning (Rabbids/Bunnies/Spawning/AI_Spawner_Template.h)
    void tuningTake(const ZombiTunning& tuning);

    // +0xEDC m_ItemPolicy (0x1023CF20)
    void itemPolicySet(i32 policy) { itemPolicy_ = policy; }

    // 0x10260BAF: one recoverable crossbow round (inventory type 104) added to the corpse's
    // AI_InteractiveObjectCallback (+0xE5C's vt+0x54, 0x10177000) per successfully attached bolt;
    // +0xE90 counts them
    void boltLootAdd();
    void boltLootRemove(i32 count);  // 0x100985A0
    i32 boltLootCount() const { return boltLootCount_; }
    bool hanging() const { return tuning_.constraint != 0; }
    OBJ* ropeObject() const { return m_Constraint; }

    // 0x10095380: `count` of `type` added to its loot (+0xE5C's vt+0x54), the spawner's items
    void lootAdd(i32 type, i32 count);

    // +0xE5C: the object's rabbids::AI_InteractiveObjectCallback (0x10093150 at the reset)
    AI_InteractiveObjectCallback* loot() const { return loot_; }
    bool decayAllowed() const override; // 0x10095C40
    void decayStart() override; // 0x10095F60
    void playerZombieKilled();  // 0x10098600: once, clear the local former-survivor record
    void playerCorpseSearched();  // 0x10099060: retire an already-dead survivor when searched
    void damageDone(Actor* attacker, f32 damage, bool killed) override;  // vt+0x164, 0x10097F00
    void pafBatchEnd(f32 damage) override;  // vt+0x168, 0x100974E0
    bool decaying() const { return decaying_; } // +0xE8B
    void smellSoundUpdate();  // 0x100957C0: proximity smell sound, after perception and interaction callbacks

    // +0xD18 (a screamer's spawn)
    void screamerSpawnedSet() { screamerSpawned_ = true; }

    // --- What the brain and the behaviours read (docs/gameplay/zombies.md 4) ---
    BunnyController* controller() const { return controller_.get(); }  // +0x2F0

    // 0x10097A00: attacking, its controller holding the player's grabber slot (C+0x157), unless
    // m_WhichController (+0x658) is 3 (0 in every zombie: the default controller)
    bool attacking() const;
    BaseEnemy_Puppet* body() const;                        // vt+0xA4
    bool hitReceived() const { return hitReceived_; }      // +0xEA8

    // --- Damage (BunnyActorDamage.cpp; docs/gameplay/melee.md 5.3) ---
    // vt+0x160 (0x10097F20): a sleeper's (or a jammer's) player attacker kept (+0x410), the
    // explosive's trigger (+0xD26, BunnyActorSpecials.cpp) and the tank's weak point (+0xE94,
    // [I] not yet), then the ActorDetector's
    // (0x10258810): the dispatch by type (0x10255510), and the detector learns its attacker
    // (BunnyActorDamage.cpp; docs/gameplay/melee.md 5.3)
    void pafReceive(const DamageInfo& paf) override;
    void burnStart(const DamageInfo& paf, bool quiet) override; // 0x10095920

    // vt+0x120 (0x10095BF0): +0xEA8 set, then the Actor's 0x10254630, which picks the hit behaviour
    // (7 standing and alive, 8 dead or down, 9 when a ragdoll may run)
    std::unique_ptr<Behaviour> hitBehaviour(const DamageInfo& paf) override;

    // vt+0x140 (0x10096850): the generic action and the sound a hit plays (BunnyActorDamage.cpp)
    void hitAction(const DamageInfo& paf, HitReaction& r) override;

    // 0x10096E90: a melee hit's stance on a standing zombie: 0x23 below m_Melee_HitCombo_PercentLife
    // [0] of its health, 0x22 below [1] (unless it's in one already); −1
    i32 meleeComboCategory() const;

    // 0x10098340: a headshot's rage, 1 / m_RageSettings[the speed category − 1].m_HeadshotsToEnrage
    void rageHeadshot();

    // The armour (the armored zombies', docs/gameplay/zombie_types.md 4): m_Armored (+0x4F8: 1
    // head, 2 spine, 4 forearms, 8 legs; the reset clears it and the helmet's damage, the take sets it),
    // m_Armored_ArmorFactor (+0x4E8), the helmet's damage (+0x4F4) and its maximum
    // (0x10260200: Easy +0xBE8, Survivor +0xC00, else +0x4F0)
    u32 armoured() const { return m_Armored; }
    void armourClear(u32 bits) { m_Armored &= ~bits; }
    f32 armorFactor() const { return m_Armored_ArmorFactor; }
    f32 helmetDamage() const { return m_Armored_HeadShotDamage; }
    void helmetDamageAdd(f32 damage) { m_Armored_HeadShotDamage = damage + m_Armored_HeadShotDamage; }
    f32 helmetMax() const;  // 0x10260200

    // +0xD2E, the doctor (the tuning's m_bIsDoctor)
    bool d2e() const { return doctor_; }

    // --- The special types (BunnyActorSpecials.cpp; docs/gameplay/zombie_types.md) ---
    bool explosive() const { return explosive_; }      // +0xD26

    // The explosive's (BunnyActorSpecials.cpp; docs/gameplay/zombie_types.md 6). 0x10096150:
    // once, its zone object's copy (+0xD28) moved to the zombie and its Effect_Explosion applied
    // and started; exploded (+0xD27)
    void explode();
    bool spitter() const { return spitter_; }          // +0xCD8

    // The spitter's (BunnyActorSpecials.cpp; docs/gameplay/zombie_types.md 5). 0x10098FF0: in
    // spitting range at the distance `distance`: the close-range latch (+0xCE4) set under
    // m_Spitter_CloseRangeAttackRadius, cleared from m_Spitter_LongRangeSpitRadius on; true when
    // clear, under m_Spitter_TooFarToSpitRadius and not crossing a link
    bool spitRange(f32 distance);

    // 0x10098DB0: the clock (+0xCDC) past its time (+0xCE0), a target, not crossing, the puppet
    // neither crawling, eating, lying nor on a ladder (categories 4, 7, 2, 3), the target's eye in
    // front of the object's sight and a clear ray between the eyes (world 0, one hit, both
    // puppets' objects left out)
    bool canSpit(Entity* target);

    // State 0x1D's enter (0x100B8A30): the clock back to 0 and its next time m_Spitter_
    // TimeBetweenTwoSpits + a draw × the random one
    void spitRearm();
    f32 spitLongRange() const { return m_Spitter_LongRangeSpitRadius; }      // +0x514 m_Spitter_LongRangeSpitRadius
    f32 spitShootNorm() const { return m_Spitter_ShootNorm; }      // +0x510 m_Spitter_ShootNorm
    u32 spitProjectile() const { return m_Spitter_Projectile; }    // +0x524 m_Spitter_Projectile (its key)
    f32 spitDamage() const { return m_Spitter_DamageInYourFace; }            // +0x52C m_Spitter_DamageInYourFace
    bool evolved() const { return evolved_; }          // +0xD25
    bool superZombie() const { return superZombie_; }  // +0xD24

    // 0x100960D0 / 0x100993E0: the previous survivor's score promotes the newly made
    // zombie after its ordinary tuning is taken (PlayerZombieSpawner 0x102373B0).
    void evolvedSet(bool on);
    void superZombieSet(bool on);
    bool screamer() const { return screamer_; }        // +0xCEC

    // Exec_Screamer_ForceScream's part (0x1023CD30): his attacker (+0x410) and the scream forced
    // (+0xCED), which his scream's test takes at once (0x100B29B0)
    void screamForcedSet(OBJRef* attacker) {
        attacker_ = attacker;
        screamForced_ = true;
    }

    // The stuck zombie (BunnyActor.cpp; docs/gameplay/zombie_types.md 10): +0xE78, its type
    // (+0xE74: 1 and 3 under a counter, 2 under a shutter) and +0xE79, the fake player zombie's
    // (0x10098870, the PlayerZombieSpawner's: not mirrored, never set)
    bool stuck() const { return stuck_; }
    i32 stuckType() const { return stuckType_; }
    bool fakePlayerZombie() const { return fakePlayerZombie_; }

    // +0xE7A: a previous survivor's zombie (0x102373B0 sets it, real or fake), which the scanner
    // names and tags as such (0x101DA670, 0x101D5BD0, 0x101DAB00)
    bool playerZombie() const { return playerZombie_; }
    bool deadStance() const { return deadStance_; }  // +0xE8A

    // The virucide (BunnyActorLoot.cpp): 0x100974D0, it carries it (+0xEB0)
    bool virucide() const { return virucide_; }
    // The carrier roll is shared. Each survivor can extract once from a normal carrier.
    bool coopCarrier() const { return virucide_ || serumTaken_; }
    void coopCarrierSet(bool carries) {
        virucideRolled_ = true;
        virucide_ = carries && !serumTaken_;
    }

    // 0x10097840: once a local player's actor has an inventory (then +0xEE0 set), a plain zombie
    // (not 0x10054120's special) carries it when the quest items hold the auto-injector (0x1FB) and
    // the random table's next value is below m_StartProbaIfAutoInjectorFull while the auto-injector
    // holds a dose, else m_StartProbaIfAutoInjectorEmpty + m_StartProbaByZombie × the enemy manager's
    // registrations since the last carrier (+0x278, reset by a carrier)
    void virucideRoll();
    void virucideExtractionResult(bool success);  // 0x10096050 / 0x10096090

    // 0x102373B0 / 0x10178170: the previous survivor's inventory on the loot callback.
    struct PlayerZombieLootItem {
        i32 type = -1, count = 0;
    };

    // `id` (the spawner's request index: 0 offline), `score` and `name` become the name tag's (+0xE7C,
    // +0xE80, +0xE84), as the spawner stores them before the loot
    void playerZombieRecordSet(bool fake, const std::vector<PlayerZombieLootItem>& items, i32 id, i32 score,
                               const std::string& name);

    // 0x1012FBC0's: the HUD deleted the tag's element (+0xEB4 cleared)
    void gamerTagForget() { gamerTag_ = nullptr; }

    // Tools: the tag (--player-zombie)
    i32 gamerTagId() const { return gamerTagId_; }
    i32 gamerTagScore() const { return gamerTagScore_; }
    const std::string& gamerTagName() const { return gamerTagName_; }
    const HudElement* gamerTag() const { return gamerTag_; }
    i32 playerZombieLootTake();  // 0x10097C80: John Doe's handover from his loot (the tools' for a real one)
    // Ours (co-op, coop.md 12.45): another player took his bag: it is hidden and his loot emptied, as the take leaves it
    void playerZombieLootEmpty();

    // 0x10099340 (the take's): the flag and the type; on, walking, no rage, no ragdoll and its
    // puppet's map for the type
    void stuckSet(bool on, i32 type);

    // The screamer (BunnyActorSpecials.cpp; docs/gameplay/zombie_types.md 9)
    // 0x100B29B0: he may scream now, `distance` his target's
    bool screamDue(f32 distance) const;

    // 0x100B68F0 (the brain's state 0x1E's exit): the clock rearmed
    void screamRearm();

    // 0x100AD8C0: his listed spawners' objects (+0xCF8); false when one is gone
    bool screamerSpawners(std::vector<OBJ*>& out) const;

    // 0x100AD830: a copy of a spawner kept (+0xD0C)
    void screamerCopyAdd(OBJ* copy);
    u32 screamerCopyCount() const { return u32(screamerCopies_.size()); }  // +0xD10
    u32 screamerMax() const { return screamerMax_; }  // +0xD20
    u32 screamerSpawnCount() const { return m_Screamer_NbZombiToSpawn; }  // +0x56C
    f32 screamerAwakeRadius() const { return m_Screamer_AwakeSleepersRadius; }  // +0x570

    // 0x10094AC0's end: his clock, his copies pruned, the aura's time
    void screamerUpdate(f32 dt);

    // 0x100963E0: a sleeper woken by a scream (its brain's part)
    bool sleeperWake();

    // vt+0xA4 (0x101A69D0): its puppet
    Puppet* enemyPuppet() const override { return puppet_; }

    // vt+0x144 (0x100967A0): 0x100011
    i32 deathGeneric() const override { return kDeathGenericAction; }

    // Tools: the last hit's reaction (its bone, the damage after the headshot's multiplier, the
    // combo's grade, dead or knocked down, the generic action, the fall, the side) and how many
    struct LastHit {
        u32 count = 0;
        u32 bone = 0;
        f32 damage = 0;
        i32 level = 0;
        bool down = false;
        bool headshot = false;
        i32 behaviour = 0;
        i32 generic = -1;
        i32 fall = 0;
        bool front = true;
    };

    const LastHit& lastHit() const { return lastHit_; }
    void hitRecord(const BehaviourHitReaction& b);

    // --- The finishing blow (BunnyActorDamage.cpp; docs/gameplay/melee.md 6) ---
    // m_finishHimCallback (+0x660, an InteractiveCallback of template type 6) offered to the player
    // (its +0xA1, the eye-point update's)
    bool finishHimOffered() const;
    InteractiveCallback* finishHim() const { return m_finishHimCallback.get(); }

    // Ours (co-op, docs/after-finishing/coop.md 12.23): a guest's finishing blow on the host's zombie, which the host runs as the
    // game's begin and use (the brain frozen, the soft collision off, the zombie's own blow played) and end (the kill)
    void coopFinishBegin() {
        finishHimBegin();
        finishHimUse();
    }
    void coopFinishEnd() { finishHimEnd(); }

    // State, for the tools
    i32 speedCategory() const { return speedCategory_; }  // +0x46C m_SpeedCategory
    f32 roamingRadius() const { return roamingRadius_; }  // +0xC10 m_RoamingRadius

    // The engage state's: m_RoamingRadius = m_RoamingRadiusAfterAttack (+0xC14)
    void roamingRadiusAfterAttack() { roamingRadius_ = roamingRadiusAfterAttack_; }

    // 0x10097810: m_RoamingCenter (+0xC1C) at the actor's position
    void roamingCenterReset();

    // 0x10096480: a roaming destination for the detector (+0x428 / +0x463)
    void roam();
    f32 aggressiveRadius() const { return aggressiveRadius_; }  // +0x588 m_AggressiveRadius
    f32 normalRadius() const { return normalRadius_; }  // +0x58C m_NormalRadius
    f32 distanceFarSee() const { return distanceFarSee_; }  // +0xC28 m_DistanceFarSee
    f32 idleExtra() const { return idleExtra_; }  // +0xE54
    void idleExtraSet(f32 seconds) { idleExtra_ = seconds; }

    // 0x10098400: +0xE44, the target within the speed category's m_RageSettings radius
    void rageRadiusSet(f32 distance);

    // 0x100983C0: the rage full, or the puppet in the run's category (0x1B)
    bool runningRage() const;
    f32 rage() const { return rage_; }  // +0xE40

    // 0x100972A0(direction, alerted, &turn, &angle): the generic action that turns the body toward
    // `direction` (0x6000001, or 0x5000002 alerted; + 1 / 3 by 90°, + 2 / 4 by 180° past 60° / 150°
    // when the puppet has it), the turn it makes (±π/2, ±π, 0) and the angle; −1 without one
    i32 turnGeneric(Gear::Vec3 direction, bool alerted, f32* turn, f32* angle) const;

    // --- The navigation links' crossing (BunnyActorLoot.cpp) ---
    // vt+0xF8 (0x10096F80): the kit action of a link type's step `sub`, −1 for none: a door
    // (0x200) DOOR_LOOP_1, _2, _END; 0x10 / 0x20 the ladder-like 0x1EA / 0x1EB; 2, 4, 8, 0x40,
    // 0x80 from 0x10097020 (the climbs' random variant, +0xE60)
    i32 linkAction(i32 type, i32 sub);

    // vt+0xFC (0x1009AF80): a step ends early: its action has custom flag 8 and signal list 1008
    // now, and the puppet touches the ground (vt+0xCC -> the puppet's vt+0x164)
    bool linkActionDone();

    // vt+0xE4 (0x100967B0): the door bash's damage rate, m_Evolve_DoorBreakCoeff for an evolved
    // zombie (+0xD25), else 1
    f32 doorBreakRate() const;

    // The attack's decision's values (0x100B3160)
    struct EnvironmentGrabDistances {
        f32 crouch;
        f32 topZombie, topPlayer;
        f32 bottomZombie, bottomPlayer;
        f32 middleZombie, middleFromBottom, middleFromTop;
    };

    const EnvironmentGrabDistances& environmentGrabDistances() const { return environmentGrabDistances_; }
    f32 prepareGrabDistance() const { return prepareGrabDistance_; }  // +0xB6C m_DistanceThresholdForPrepareGrab
    f32 avoidHeightMinGrab() const { return avoidHeightMinGrab_; }  // +0xB60 m_AvoidHeightMin_Grab
    f32 avoidHeightMinPunch() const { return avoidHeightMinPunch_; }  // +0xBB8 m_AvoidHeightMin_Punch
    f32 forbiddenGrabAngle() const { return forbiddenGrabAngle_; }  // +0xBA8 m_ForbiddenGrabAngle
    f32 distanceToLaunch() const { return distanceToLaunch_; }  // +0x5B0 m_DistanceToLaunchFirstattack
    f32 margeToLaunch() const { return margeToLaunch_; }  // +0x5B4 m_MargeToLaunchFirstattack

    // 0x100967E0: the health's coefficient of the profile's difficulty (0x101BD080 / 0x101BD280):
    // m_Health_EasyCoef (+0xBE0) in Easy, m_Health_SurvivorCoef (+0xBF4) in Survivor, else 1
    f32 healthCoefficient() const;

    // 0x10096730: m_DamageFirstattack_Punch (+0xBC8) × the difficulty's coefficient: Easy
    // m_DamageFirstAttack_Punch_EasyCoef (+0xBE4), Survivor ..._SurvivorCoef (+0xBF8), else 1
    f32 punchDamage() const;

    // The punch's chance by the target's health (0x100B3160): +0xBD0 m_CurveToPunchFromPlayerHealth,
    // in Easy ..._Easy (+0xBD8), in Survivor ..._Survivor (+0xBEC)
    MathCurve* punchCurve() const;

    // 0x100B2D30: the attack must be a punch (the first one, +0xD2C, unless Survivor without
    // m_ForceFirstPunch_Survivor; a jammer's that wouldn't kill; an explosive or armored zombie
    // that can't grab)
    bool forcePunch(bool lethal) const;

    // 0x100B2D10: a jammer's lethal punch (+0x478)
    bool jammerLethal(bool lethal) const { return m_RadarJammer_Enabled && lethal; }

    // The prepares' dodge settings: the type (1 distance, 2 angle, 3 both, 4..7 with the push), the
    // distance, the angle (degrees), the height, the window, the dodge prompt's start and the
    // debug display. The grab's m_AvoidGrabType, m_AvoidDistanceMin, m_AvoidAngleMin,
    // m_AvoidHeightMin_Grab, m_AvoidIsPossibleTime, m_StartQTETime, m_DebugPrepareGrab (+0xB54..);
    // the punch's m_AvoidPunchType, m_AvoidDistanceMin_Punch, ... (+0xBAC..)
    struct Avoid {
        i32 type = 0;
        f32 distance = 0, angle = 0, height = 0, window = 0, qteStart = 0;
        bool debug = false;
    };

    const Avoid& avoidGrab() const { return avoidGrab_; }
    const Avoid& avoidPunch() const { return avoidPunch_; }
    f32 prepareGrabCoolDown() const { return prepareGrabCoolDown_; }  // +0xB74 m_PrepareGrabCoolDownTime
    f32 repelCoolDown() const { return repelCoolDown_; }  // +0xB78 m_PrepareGrab_RepelCooldown
    f32 biteDamage() const { return biteDamage_; }  // +0x59C m_DamageFirstattack

    // +0xBA0 m_PrepareGrab_RotationSpeedCoeffCurve
    MathCurve* prepareTurnCurve() const { return prepareTurnCurve_; }
    f32 jammerPunchDamage() const { return jammerPunchDamage_; }  // +0x49C m_JammerDamageFirstattack_Punch
    bool jammer() const { return m_RadarJammer_Enabled; }  // +0x478 m_RadarJammer_Enabled

    // 0x10054120: an explosive, radar jammer, armoured, spitter, screamer or super zombie (+0xD26,
    // +0x478, +0x4F8, +0xCD8, +0xCEC, +0xD24): the weapons' critical spares it
    bool special() const {
        return explosive_ || m_RadarJammer_Enabled || m_Armored != 0 || spitter_ || screamer_ || superZombie_;
    }

    // The radar jammer (BunnyActorSpecials.cpp; docs/gameplay/zombie_types.md 8)
    // vt+0xE0 (0x10097500): a jammer's losses that don't kill added up (+0xCBC), then the Actor's
    void healthSet(f32 value, bool head, bool notify) override;

    // 0x100B2540: alive with m_JammerDamageBeforeTeleport (+0x484) taken since the last teleport
    bool jammerTeleportDue() const;
    void jammerDamageReset() { jammerDamage_ = 0.0f; }  // (state 0x1C's enter)
    f32 jammerDamageTaken() const { return jammerDamage_; }  // +0xCBC (tools)

    // +0xCA8: the brain's teleport state (0x1C) active, as its tick last wrote it
    void jammerTeleportingSet(bool on) { jammerTeleporting_ = on; }
    bool jammerTeleporting() const { return jammerTeleporting_; }  // +0xCA8, 0x1004BC40

    // 0x100A5E40: her teleport points' objects (+0xCB0)
    std::vector<OBJ*> jammerPointObjects() const;
    f32 jammerPointsRadiusMin() const { return m_JammerTeleportPointsRadiusMin; }  // +0x498
    f32 jammerReappearTime() const { return m_JammerTimeBeforeReappearing[0]; }  // +0x488
    f32 jammerReappearIn() const { return m_JammerTimeBeforeReappearingMaxRand; }  // +0xCC8
    f32 jammerReattackTime() const { return m_JammerTimeBeforeReAttaquing[0]; }  // +0x490
    f32 jammerReattackIn() const { return m_JammerTimeBeforeReAttaquingMaxRand; }  // +0xCCC

    // 0x100A5F00's draws: +0xCC8 and +0xCCC anew
    void jammerDrawsAfterTeleport();

    // 0x10098320 (the enemy manager's): a jammer whose death isn't handled (+0xCC3)
    bool jammerAlive() const;

    // +0xCC1 / +0xCC2 / +0xCC3: her death finished (the scripts' scan), searched, handled; +0xCC4
    bool jammerFinished() const { return cc1_; }
    bool jammerSearched() const { return jammerSearched_; }
    bool jammerDeathHandled() const { return jammerDeathHandled_; }
    void jammerFinishedSet() { cc1_ = true; }
    void jammerSearchedSet() { jammerSearched_ = true; }  // (the loot's begin check, 0x10177B70)
    void jammerDeathHandledSet() { jammerDeathHandled_ = true; }
    Gear::Vec3 jammerTorchOffset() const { return m_JammerFlashLight_OffsetPos; }
    Gear::Vec3 jammerTorchRotations() const { return m_JammerFlashLight_OffsetRotations; }
    bool jammerNeedBooh() const { return jammerNeedBooh_; }

    // +0xD2C: the next attack is the first (cleared by the punch state's exit, 0x100B68D0)
    void firstAttackClear() { firstAttackPunch_ = false; }

    // +0xD2D: a jammer's punch found the player's health under its damage (0x100A0500)
    bool lethalPunch() const { return lethalPunch_; }
    void lethalPunchSet(bool on) { lethalPunch_ = on; }

    // +0xE58: a missed grab's cool-down over (0x100AAD00)
    bool grabCoolDownOver() const { return grabCoolDownOver_; }
    void grabCoolDownOverSet(bool on) { grabCoolDownOver_ = on; }

    // 0x10098380: a missed grab's rage, 1 / m_MissedGrabsToEnrage of the speed category's settings
    void rageMissedGrab();
    const std::vector<ScriptPhase>& phases() const { return m_ScriptPhases; }  // +0x5C4
    std::vector<ScriptPhase>& phasesMutable() { return m_ScriptPhases; }
    bool phasesLoop() const { return tuning_.scriptedPhaseMode != 0; }  // +0xD7C (the tuning's m_ScriptedPhaseMode)
    f32 sleeperImmediate() const { return m_sleeperImmediateDetectionDistance; }  // +0xC38
    f32 sleeperAngleMax() const { return m_sleeperPlayerAngleMax; }  // +0xC3C
    f32 sleeperDuration(i32 index) const { return sleeperDuration_[index]; }  // +0xC44 / +0xC48
    f32 habituationTime() const { return habituationTime_; }  // +0xC2C m_TimeBeforeDecrementProba
    f32 habituationRate() const { return habituationRate_; }  // +0xC30 m_ProbaDecrementation

    // +0xE8A: a scripted phase laid it dead (0x100ADA60)
    void deadStanceSet() { deadStance_ = true; }

    // Entity's and Actor's virtuals
    Gear::Vec3 eye() const override;  // vt+0x5C (0x100534E0 -> the puppet's vt+0xF0)

    // vt+0x184 (0x10095CC0): a jammer's +0xCC1; a dead stance's (+0xE8A) once its puppet is fully
    // ragdolled (+0x282; without a puppet at once); else at once
    bool deathClockOn() const override;
    bool deathCounting() const override;  // 0x10096010: retain the former survivor while loot remains

    // vt+0x1A0 (0x10095FD0): the Actor's (0x10254CC0), then, made cheap, its puppet's sound list
    // +0xA84 stopped when +0xAAC (0x1008D770, 0x1008D9F0)
    void corpseSet(bool cheap) override;
    f32 maxSpeed() const override;  // vt+0x64 (0x10097490 -> the puppet's vt+0xA4)
    bool blocked(bool walls, bool actors, bool strict) const override;  // vt+0x17C (0x100974B0)

    // vt+0xF0 (0x10097450): the link types its paths may use (the Actor's, 0x10255110), only the
    // default and drop links (9) once its puppet has lost a leg (0x10266E60)
    u32 pathLinkTypes() const override;

    // State, for the tools
    bool registered() const { return registered_; }  // with the enemy manager
    i32 phaseStance() const { return m_ScriptPhases.empty() ? 0 : m_ScriptPhases[0].stance; }
    bool hasPhase() const { return !m_ScriptPhases.empty(); }
    bool sleeping() const { return sleeper_; }  // +0xE89

protected:
    i32 rank() const override { return 30; }  // vt+0xC4 (0x100A09B0)

    // vt+0x48 (0x10094AC0)
    void update1(f32 dt) override;

    // vt+0x4C (0x10257C80 -> 0x10253CB0): when the AI may think (vt+0x130), the controller's tick,
    // then the behaviour manager
    void update2(f32 dt) override;

public:
    // vt+0x130 (0x10095790): the Entity's game-active bit (0x10254310) and the player manager's
    // NPC test (0x10288DA0 on DAT_1038D7B4+0x44: no playing cinematic with m_LockNPCs)
    bool mayThink() const override;

protected:
    // vt+0x50 (0x10094640): (frozen: nothing) the command resolved into the puppet's target
    // (0x102531D0 -> 0x1025B300); with the first player, the explosive's gas leak and the jammer's
    // torch (every other zombie's clearing its curve), then the former survivor's name tag
    // (+0xE7A, BunnyActorDamage.cpp)
    void update3(f32 dt) override;
    void controllerForget() override;

    // vt+0xBC (0x10097D80, BunnyActor.cpp): the Actor's (0x10255420: its paf record taken
    // out), then a zombie with no health left whose death's clock counts (vt+0x188, deathCounting)
    // is out of the enemy manager's lists (0x10292B70) and its sonar entry out of the players list's
    // (0x101F12C0) and on the entity manager's destroy list (0x102A7010): a corpse whose object stops
    // applying is destroyed, not kept (m_KeepCadaver zombies and a former survivor's with loot left
    // are kept: their clock doesn't count)
    void deactivated() override;

    // vt+0x1A8 (0x10095D50), the death behaviour's start: the Entity's (0x10254C90: the +0x18
    // gate's vt+8, none here), the stimuli meant for this zombie only dropped (0x102959F0), the
    // puppet's rain attachments let go (0x10266250, OT-1223), the super zombie's look and the spitter's
    // smoke off (0x1026AA80, 0x1026A250), the run-time control bit 0x40000 cleared on its object and its
    // puppet's (OBJ_ControlSet); a screamer's (or his spawn's) aura and burst let go (0x10269D90,
    // 0x10269D20); the former survivor's death (+0xE7A without +0xE8A, 0x10098600: playerZombieKilled)
    void deathStart() override;

    // vt+0xB4 (0x10097E10), its object's BeforeDestroy_CB's last step: out of the enemy manager's
    // lists (0x10292B70), its sonar entry out of the players list's (0x101F12C0), then the puppet let
    // go and destroyed (0x1025C270). A former survivor's name tag removed (0x1012FBC0).
    // [I] Not mirrored: the +0xEE8 object's destruction (never made here)
    void teardown() override;

    // Its sonar entry (+0xEB8, docs/gameplay/minimap.md 3), which the minimap's sonar finds
    const SonarActor& sonarEntry() const { return sonar_; }

private:
    // 0x10098940: the sleeper's perception switched on (detector type 0, m_sleeperDetectionDistance,
    // vision and hearing only, m_SleeeperDetection_TargetLifeTime) or back
    void sleeperSet(bool on);

    // 0x10098430: the rage by the speed category, and the run's start at full rage
    void rageUpdate(f32 dt);

    // The special types (BunnyActorSpecials.cpp): their reflected fields (the constructor's
    // part), the take's armored block (0x100994A0, before the perception), its blocks of the
    // jammer, the explosive, the spitter, the evolved, the super zombie, the screamer and the
    // doctor (after m_KeepCadaver), and the path's link types (0x100975C0)
    void specialsRead(const reflx::View& values);
    void armouredTake(const ZombiTunning& tuning);
    void specialsTake(const ZombiTunning& tuning);
    void linkTypesSet();

    // The explosive (BunnyActorSpecials.cpp): its zone object's copy (the take's and the
    // start's), the paf receiver's trigger (true when it exploded: the paf is now a kill, 0x80000)
    // and the gas leak (vt+0x50's part)
    void explosiveZoneMake();
    bool explosiveTrigger(DamageInfo& paf);
    void gasLeakUpdate(f32 playerDistance);

    // vt+0x50's jammer part (0x10094640): every other zombie clears the player's jammer curve; a
    // jammer beyond m_JammerRadiusNotToFlick starts one every m_JammerTimeBetween2Flick + a draw
    void jammerTorchUpdate(PlayableActor& player, f32 distance, f32 dt);

    // vt+0x50's tail (0x10094640, BunnyActorDamage.cpp): the former survivor's name tag, made once and
    // put at the zombie's head every frame it is in front of the player and the camera
    void gamerTagUpdate(PlayableActor& player, f32 dt);

    // 0x10097E10's part: the tag removed from the HUD (gamerTagRemoverEvent)
    void gamerTagRemove();

    // The finishing blow's callback (BunnyActorDamage.cpp): its part of the reset (0x1009B940:
    // the modifier and object, 0x1015E270; its reset, vt+0x10; its five delegates), of the eye-point
    // update (0x1009A930: its base point and direction, its enable), and the delegates: the test
    // (+0x168, 0x10095720), the last test (+0x178, 0x10097AE0), the begin (+0x188, 0x10098AD0), the
    // use (+0x198, 0x10099080) and the end (+0x1A8, 0x100991A0: the kill)
    void finishHimReset();
    void finishHimRefresh();

    // 0x1009A930's loot part (BunnyActorLoot.cpp; docs/gameplay/loot.md 6): its container's
    // callbacks' bases (0x10098800: the object's position, or the finishing blow's point for the
    // fake player zombie; the sight), its AI modifier applied only on a corpse that may be searched
    // (dead, its puppet in category 2 or 1, not a jammer whose death isn't handled, +0xE8B clear),
    // unless the doctor's (+0xD2E); a corpse's point at its bone 0x1630ABF4's height once fully
    // ragdolled (0x100986E0). The finishing blow's enable (`finishOn`) also needs the loot's enter
    // callback not in use
    bool lootRefresh(const Gear::Vec3& finishPoint, bool& finishOn);
    bool finishHimTest(Player* player) const;
    bool finishHimLastTest(Player* player) const;
    bool finishHimBegin();
    void finishHimUse();
    void finishHimEnd();

    // 0x100953D0 (BunnyActor.cpp): during a push reaction's window (the puppet's pushed id
    // `id`), each zombie whose body zone the puppet's soft collision zone overlaps, once, gets a
    // paf: 0x8002 in the id-1 part with the velocity toward it above 0.9, else 0x8004
    void pushNeighbours(i32 id);

    // The reflected fields this code reads (0x1009BF30)
    i32 m_SpeedCategory = 0;  // m_SpeedCategory as the data has it
    f32 m_Health_EasyCoef = 1;  // +0xBE0 m_Health_EasyCoef
    f32 m_Health_SurvivorCoef = 1;  // +0xBF4 m_Health_SurvivorCoef
    f32 m_DamageFirstAttack_Punch_EasyCoef = 1;  // +0xBE4 m_DamageFirstAttack_Punch_EasyCoef
    f32 m_DamageFirstAttack_Punch_SurvivorCoef = 1;  // +0xBF8 m_DamageFirstAttack_Punch_SurvivorCoef
    bool m_ForceFirstPunch_Survivor = false;  // +0xBFC m_ForceFirstPunch_Survivor
    f32 m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Easy =
        0;  // +0xBE8 m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Easy
    f32 m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Survivor =
        0;  // +0xC00 m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Survivor
    f32 aggressiveRadius_ = 0;  // +0x588
    f32 normalRadius_ = 0;  // +0x58C
    f32 distanceToLaunch_ = 0;  // +0x5B0
    f32 margeToLaunch_ = 0;  // +0x5B4
    f32 avoidHeightMinGrab_ = 0;  // +0xB60
    EnvironmentGrabDistances environmentGrabDistances_{};  // +0xB80..0xB9C
    f32 prepareGrabDistance_ = 0;  // +0xB6C
    f32 forbiddenGrabAngle_ = 0;  // +0xBA8
    f32 avoidHeightMinPunch_ = 0;  // +0xBB8
    f32 m_DamageFirstattack_Punch = 0;  // +0xBC8 m_DamageFirstattack_Punch
    MathCurve* m_CurveToPunchFromPlayerHealth = nullptr;  // +0xBD0 m_CurveToPunchFromPlayerHealth
    MathCurve* m_CurveToPunchFromPlayerHealth_Easy = nullptr;  // +0xBD8 m_CurveToPunchFromPlayerHealth_Easy
    MathCurve* m_CurveToPunchFromPlayerHealth_Survivor = nullptr;  // +0xBEC m_CurveToPunchFromPlayerHealth_Survivor
    f32 roamingRadiusAfterAttack_ = 0;  // +0xC14
    OBJRef* interestPoint_ = nullptr;  // +0xEAC: the interest point the last roam took a ticket of
    Gear::Vec3 roamingCenter_;  // +0xC1C
    f32 distanceFarSee_ = 0;  // +0xC28
    f32 habituationTime_ = 0;  // +0xC2C
    f32 habituationRate_ = 0;  // +0xC30
    f32 m_sleeperDetectionDistance = 0;  // +0xC34 m_sleeperDetectionDistance
    f32 m_sleeperImmediateDetectionDistance = 0;  // +0xC38 m_sleeperImmediateDetectionDistance
    f32 m_sleeperPlayerAngleMax = 0;  // +0xC3C m_sleeperPlayerAngleMax
    f32 m_SleeeperDetection_TargetLifeTime = 0;  // +0xC40 m_SleeeperDetection_TargetLifeTime
    f32 sleeperDuration_[2] = {};  // +0xC44 / +0xC48
    struct Rage {
        f32 radius = 0, timeToEnrage = 0, timeToCoolDown = 0, headshotsToEnrage = 0, missedGrabsToEnrage = 0;
    } rageSettings_[3];  // +0xC4C m_RageSettings (0x14 each)
    Avoid avoidGrab_;  // +0xB54..+0xB70
    Avoid avoidPunch_;  // +0xBAC..+0xBC4
    f32 prepareGrabCoolDown_ = 0;  // +0xB74
    f32 repelCoolDown_ = 0;  // +0xB78
    f32 biteDamage_ = 0;  // +0x59C
    f32 m_Evolve_DoorBreakCoeff = 1;  // +0x550 m_Evolve_DoorBreakCoeff
    MathCurve* prepareTurnCurve_ = nullptr;  // +0xBA0
    f32 jammerPunchDamage_ = 0;  // +0x49C
    bool lethalPunch_ = false;  // +0xD2D
    bool grabCoolDownOver_ = false;  // +0xE58
    bool m_RadarJammer_Enabled = false;  // +0x478 m_RadarJammer_Enabled

    // State
    std::unique_ptr<BunnyController> controller_;  // +0x2F0
    i32 speedCategory_ = 0;  // +0x46C
    f32 m_SmellDistanceOffset = 0;  // +0xC88 m_SmellDistanceOffset
    f32 roamingRadius_ = 0;  // +0xC10
    bool firstAttackPunch_ = true;  // +0xD2C
    f32 rage_ = 0;  // +0xE40
    bool inRageRadius_ = false;  // +0xE44
    f32 idleExtra_ = 1;  // +0xE54
    i32 linkVariant_ = 0;  // +0xE60: the climb's variant, or −1 a drop from a crawl
    bool sleeper_ = false;  // +0xE89
    bool deadStance_ = false;  // +0xE8A: a scripted phase's dead stance (0x100ADA60)
    physics::Joint* rope_ = nullptr;  // +0xEF4: the hung zombie's rope (0x100994A0)
    OBJ* m_Constraint = nullptr;  // +0xEF0: the rope's object (m_Constraint's)
    MDF* ropeSkeleton_ = nullptr;  // +0xEEC: its skeleton
    bool cc1_ = false;  // +0xCC1: a jammer's death finished (the death behaviour's)
    bool jammerSearched_ = false;  // +0xCC2: her corpse searched (the loot's begin check: [I] not mirrored)
    bool jammerDeathHandled_ = false;  // +0xCC3: her death handled (the death behaviour's)
    bool jammerTeleporting_ = false;  // +0xCA8
    f32 jammerDamage_ = 0;  // +0xCBC: the damage since the last teleport
    i32 itemPolicy_ = 0;  // +0xEDC
    i32 boltLootCount_ = 0;  // +0xE90: the bolts its loot holds
    bool decaying_ = false;  // +0xE8B, cleared by the reset
    AI_InteractiveObjectCallback* loot_ = nullptr;  // +0xE5C
    bool screamerSpawned_ = false;  // +0xD18
    bool registered_ = false;

    // +0x5C4: the data's own list (m_ScriptPhases) from the creation; the take replaces it
    std::vector<ScriptPhase> m_ScriptPhases;
    ZombiTunning tuning_;  // +0xD30: the spawner's, copied (0x10094350)

    // The special types' values (0x1009BF30): health, headshot multiplier, punch
    struct SpecialStats {
        f32 health = 0, headshot = 0, punch = 0;
    };

    SpecialStats m_JammerHealth;  // +0x4AC m_JammerHealth, +0x4B0 m_Jammer_HeadShot (the punch: +0x49C)
    SpecialStats m_Explosif_;  // +0x4D8, +0x4DC, +0x4E0 m_Explosif_*
    SpecialStats m_Armored_;  // +0x4FC, +0x500, +0x504 m_Armored_*
    SpecialStats m_Spitter_;  // +0x538, +0x53C, +0x540 m_Spitter_*
    SpecialStats m_Evolve_;  // +0x544, +0x548, +0x54C m_Evolve_*
    SpecialStats m_SuperZombie_;  // +0x554, +0x558, +0x55C m_SuperZombie_*
    SpecialStats m_Screamer_;  // +0x574, +0x578, +0x57C m_Screamer_*
    f32 m_Armored_BurnDuration = 0;  // +0x508 m_Armored_BurnDuration
    bool m_Armored_CanGrab = false;  // +0x4EC m_Armored_CanGrab
    bool m_Explosif_CanGrab = false;  // +0x4D6 m_Explosif_CanGrab
    u32 m_Explosif_EffectZoneObj = 0;  // +0x4CC m_Explosif_EffectZoneObj (its key)
    bool m_Explosif_ExplodeOnMembersShoot = false;  // +0x4D4 m_Explosif_ExplodeOnMembersShoot
    bool m_Explosif_ExplodeOnPush = false;  // +0x4D5 m_Explosif_ExplodeOnPush
    f32 m_Explosif_DistanceToStopSound = 0;  // +0x4E4 m_Explosif_DistanceToStopSound
    Gear::Vec3 m_JammerFlashLight_OffsetPos{};  // +0x4B4 m_JammerFlashLight_OffsetPos
    Gear::Vec3 m_JammerFlashLight_OffsetRotations{};  // +0x4C0 m_JammerFlashLight_OffsetRotations
    f32 m_JammerDamageBeforeTeleport = 0;  // +0x484 m_JammerDamageBeforeTeleport
    f32 m_JammerTeleportPointsRadiusMin = 0;  // +0x498 m_JammerTeleportPointsRadiusMin
    f32 m_JammerRadiusNotToFlick = 0;  // +0x4A0 m_JammerRadiusNotToFlick
    f32 m_JammerTimeBeforeReappearing[2] = {};  // +0x488 / +0x48C m_JammerTimeBeforeReappearing (MaxRand)
    f32 m_JammerTimeBeforeReAttaquing[2] = {};  // +0x490 / +0x494 m_JammerTimeBeforeReAttaquing (MaxRand)
    f32 m_JammerTimeBetween2Flick[2] = {};  // +0x4A4 / +0x4A8 m_JammerTimeBetween2Flick (MaxRand)
    f32 spitterSpitTime_[2] = {};  // +0x51C / +0x520 m_Spitter_TimeBetweenTwoSpits (Random…)
    f32 m_Spitter_TooFarToSpitRadius = 0;  // +0x50C m_Spitter_TooFarToSpitRadius
    f32 m_Spitter_ShootNorm = 0;  // +0x510 m_Spitter_ShootNorm
    f32 m_Spitter_LongRangeSpitRadius = 0;  // +0x514 m_Spitter_LongRangeSpitRadius
    f32 m_Spitter_CloseRangeAttackRadius = 0;  // +0x518 m_Spitter_CloseRangeAttackRadius
    u32 m_Spitter_Projectile = 0;  // +0x524 m_Spitter_Projectile
    f32 m_Spitter_DamageInYourFace = 0;  // +0x52C m_Spitter_DamageInYourFace
    f32 screamerTimer_[2] = {};  // +0x560 / +0x564 m_Screamer_TimerToScream (RandMax)
    f32 m_SpawnedFromScreamer_TimeWithVFX = 0;  // +0x584 m_SpawnedFromScreamer_TimeWithVFX
    f32 m_Screamer_TimeWithVFX = 0;  // +0x580 m_Screamer_TimeWithVFX

    // Their state (the take's)
    i32 m_JammerType = 0;  // +0x47C m_JammerType (the tuning's)
    f32 m_RadarJammer_Radius = 0;  // +0x480 m_RadarJammer_Radius (the tuning's m_JamRadius)
    bool jammerNeedBooh_ = false;  // +0xCC4
    f32 m_JammerTimeBeforeReappearingMaxRand = 0;  // +0xCC8: m_JammerTimeBeforeReappearingMaxRand × a draw
    f32 m_JammerTimeBeforeReAttaquingMaxRand = 0;  // +0xCCC: m_JammerTimeBeforeReAttaquingMaxRand × a draw
    f32 m_JammerTimeBetween2FlickMaxRand = 0;  // +0xCD0: m_JammerTimeBetween2FlickMaxRand × the draw
    f32 jammerFlickClock_ = 0;  // +0xCD4: the same at the take
    std::vector<u32> jammerPoints_;  // +0xCB0: the teleport points (the tuning's)
    bool explosive_ = false;  // +0xD26
    bool exploded_ = false;  // +0xD27
    OBJRef* explosiveZone_ = nullptr;  // +0xD28: the zone object's copy (its reference)
    bool spitter_ = false;  // +0xCD8
    f32 spitClock_ = 0;  // +0xCDC: counted by vt+0x48 (every zombie)
    f32 spitIn_ = 0;  // +0xCE0: m_Spitter_TimeBetweenTwoSpits + a draw × Random…
    bool spitE4_ = false;  // +0xCE4
    bool evolved_ = false;  // +0xD25
    bool superZombie_ = false;  // +0xD24
    bool screamer_ = false;  // +0xCEC
    bool screamForced_ = false;  // +0xCED
    f32 screamClock_ = 0;  // +0xCF0
    f32 screamIn_ = 0;  // +0xCF4: m_Screamer_TimerToScream + a draw × RandMax

    // +0xCF8..+0xD04: the spawners it copies (a tag, begin, size, capacity; the tuning's)
    std::vector<u32> screamerList_;
    u32 screamerMax_ = 0;  // +0xD20
    f32 screamerVfxIn_ = -1;  // +0xD1C: the aura's time left, −1 for good
    std::vector<OBJRef*> screamerCopies_;  // +0xD0C: his spawners' copies
    f32 m_Screamer_NoScreamRadius = 0;  // +0x568 m_Screamer_NoScreamRadius
    u32 m_Screamer_NbZombiToSpawn = 0;  // +0x56C m_Screamer_NbZombiToSpawn
    f32 m_Screamer_AwakeSleepersRadius = 0;  // +0x570 m_Screamer_AwakeSleepersRadius
    bool doctor_ = false;  // +0xD2E
    i32 stuckType_ = 0;  // +0xE74
    bool stuck_ = false;  // +0xE78
    bool fakePlayerZombie_ = false;  // +0xE79
    bool playerZombie_ = false;  // +0xE7A
    bool playerZombieKilled_ = false;  // +0xE7B, 0x10098600

    // The former survivor's name tag (BunnyActorDamage.cpp): the survivor's index (+0xE7C, −1 from
    // the constructor, 0x100933C0), score (+0xE80) and name (+0xE84, a copy of the localised string,
    // 0x10009CF0) the spawner stores (0x102373B0), the latch of the tag's first frame play (+0xE88) and
    // the HUD's element (+0xEB4; the HUD owns it)
    i32 gamerTagId_ = -1;
    i32 gamerTagScore_ = 0;
    std::string gamerTagName_;
    bool gamerTagShown_ = false;
    HudElement* gamerTag_ = nullptr;

    // +0xEB8: its sonar entry, registered at its start (0x1009B4D0 -> 0x101F10D0), kept at its place and
    // detectable while alive and its puppet not in category 6 by its command update (0x1009AFF0), out
    // when it's killed (0x10097500), at its teardown (0x10097E10) and its end (0x10093C00)
    SonarActor sonar_;
    bool serumTaken_ = false;
    bool virucide_ = false;  // +0xEB0
    bool virucideRolled_ = false;  // +0xEE0: 0x10097840 found the player (or the policy isn't 0)
    i32 m_VirucidePolicy = 0;  // +0xEE4: the tuning's m_VirucidePolicy (0x100994A0)
    f32 m_StartProbaIfAutoInjectorFull = 0;  // +0xC8C m_StartProbaIfAutoInjectorFull
    f32 m_StartProbaIfAutoInjectorEmpty = 0;  // +0xC90 m_StartProbaIfAutoInjectorEmpty
    f32 m_StartProbaByZombie = 0;  // +0xC94 m_StartProbaByZombie
    i32 weakPoint_ = 0;  // +0xE94: the tank's weak point (no tank in the data)
    bool hitReceived_ = false;  // +0xEA8 (vt+0x120)
    f32 m_Melee_HitCombo_PercentLife[2] = {};  // +0xC08 m_Melee_HitCombo_PercentLife
    u32 m_Armored = 0;  // +0x4F8 m_Armored
    f32 m_Armored_ArmorFactor = 0;  // +0x4E8 m_Armored_ArmorFactor
    f32 m_Armored_HeadShotDamage = 0;  // +0x4F4 m_Armored_HeadShotDamage
    f32 m_Armored_HeadShotDamageMaxBeforeRemoveHelmet = 0;  // +0x4F0 m_Armored_HeadShotDamageMaxBeforeRemoveHelmet
    LastHit lastHit_;
    void virucideCallbackReset();
    void virucideCallbackRefresh(bool lootable);
    void virucideDoctorSetup();
    std::unique_ptr<InteractiveCallback> m_takeSerumCallback;  // +0x8D0 m_takeSerumCallback
    StringStruct serumText_;
    StringStruct m_Text_ExtractDoctorEye;  // m_Text_ExtractDoctorEye
    std::unique_ptr<InteractiveCallback> m_finishHimCallback;  // +0x660 m_finishHimCallback

    // +0xE64..+0xE70: the objects a push window has pushed (a tag, begin, size, capacity)
    std::vector<OBJRef*> pushed_;

    // The offsets of the class that ours holds no member for, each with its proof in
    // docs/gameplay/zombie_actor_fields.md (the DLL's reader or writer, and why nothing in the shipped data reaches it):
    //   reflected, never read by zombie code: +0x468 m_displayDebugAttack, +0x470 m_V1ToV2Limit, +0x474 m_V2ToV3Limit,
    //     +0x530 m_Spitter_DyingEffectZoneObj, +0x590 m_ZdeRadius, +0x594 m_ZdeOffset, +0x598 m_MinRadiusToEatDeadPlayer,
    //     +0x5A0 m_DamageFirstattack_NonLethal, +0x5A4 / +0x5A8 / +0x5AC m_Width / Length / HeightFirstattack, +0x5B8
    //     m_CooldownFirstattack, +0x5BC m_CurveDistanceDurationFirstattack, +0xB7C m_AvoidDistance1MMin, +0xBCC
    //     m_PercentToPunch, +0xC04 m_TimeToExitFromWolfTrap, +0xC18 m_DisplayRoamingRadius
    //   runtime: +0xC98..+0xCA4 the former survivor's network identity (-1 offline), +0xCC0 a dead byte, +0xCD9 / +0xCE8 /
    //     +0xE8C the spitter's dying zone (latch, copy, flag), +0xE45 the wolf trap's flag, +0xE46 a byte the start
    //     clears, +0xE7C / +0xE80 / +0xE84 / +0xE88 and +0xEB4 the former survivor's name tag (id, score, name, shown
    //     latch, HUD element: OT-0326), +0xE98 the scanner pickable cache of the weak point's debug marks, +0xEA4 the
    //     constant 16.0 (written, never read), +0xEE8 the optional zombie object (never made)
};

}  // namespace Rabbids
