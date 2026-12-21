#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Coop/CoopLink.h"

#include <bit>
#include <cmath>

#include "Rabbids/Flow/Universe.h"
#include "Gear/Logging/Log.h"
#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Bunnies/BunnyController/BunnyController.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Gameplay/Loot/ItemsDropManager.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Bunnies/InterestManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Weapons/DamageInfo.h"

// rabbids::BunnyActor, a zombie's actor (the class is in BunnyActor.h; its special types are in
// BunnyActorSpecials.cpp, its hits in BunnyActorDamage.cpp, its loot in BunnyActorLoot.cpp). This file holds, in order:
// the actor's life cycle (the constructor, the reset, the teardown, the init, the start and the three updates of its
// frame, vt+0x48 / vt+0x4C / vt+0x50, with the death's start); the rage, the sleeper and the roam; the take of the
// spawner's tuning; then the small parts that were files of their own: the smell sound, the stuck zombie, the decay,
// the difficulty's values, the burn and the push of its neighbours. Each part keeps its own comments, addresses and
// markers. This unit is built with -ffp-contract=off (docs/after-finishing/cleanup-plan.md, wave 4): the pragmas
// below, one in front of the smell sound (fused, as the DLL's) and the others where the code was, are its contract.
// Was: bunny_actor.cpp, bunny_actor_sound.cpp, bunny_actor_stuck.cpp, bunny_actor_decay.cpp,
// bunny_actor_difficulty.cpp, bunny_actor_burn.cpp, bunny_actor_push.cpp (wave 4.2).
// Specified by docs/gameplay/zombies.md, docs/gameplay/zombie_types.md and docs/gameplay/melee.md.

namespace Rabbids {

namespace {

constexpr f32 kPi = 3.1415927f;
constexpr f32 kTwoPi = 6.2831855f;

// Counts
constexpr u32 kSpeedCategoryCount = 3;  // speed categories 1..3: one rage setting each (m_RageSettings)
constexpr u32 kPlayerSlotCount = 4;  // the player manager's slots the zombie looks through
constexpr size_t kMeleeHitComboCount = 2;  // m_Melee_HitCombo_PercentLife has two grades
constexpr u32 kZombieBehaviourSlotCount = 0xBF;  // the zombies' behaviour table (DAT_10366930, 0x1025DE10(0xBF))

// The perception's capacity bits (0x10258BC0, ActorDetector)
constexpr u32 kCapacityInterestPoints = 0x1000;  // a roaming zombie's interest points
constexpr u32 kCapacitySleeper = 0x110;  // a sleeper's vision and hearing only (0x10098940)

// The detector's types (m_DetectorType, 0x10098940)
constexpr i32 kDetectorTypeSleeper = 0;  // the sleeper's perception
constexpr i32 kDetectorTypeOmniscient = 2;  // knows where the player is (vt+0x150)

// The puppet's categories (Puppet::category). [V] 0x1B is the run (Rage: BunnyPuppet); 0 the upright walk
// (docs/gameplay/zombies.md 4.4); 6 the sleeper (the sonar's and the sleeper's tests, 0x102720B0); 3 the climb
// (ZombiePathMove)
constexpr i32 kCategoryUpright = 0;

// [I] 2 is the pose after the get-up; a sleeper's too (0x10098940), and no flinch in it (0x10095920)
constexpr i32 kCategoryGround = 2;
constexpr i32 kCategoryClimbing = 3;
constexpr i32 kCategorySleeper = 6;
constexpr i32 kCategoryNoFlinch = 7;  // [I] a pose a burn's first flinch is not played in (0x10095920)
constexpr i32 kCategoryRage = 0x1B;

// The object's run-time control bit that ignores the sectors (OBJ_ControlSet): the take's m_IgnoreSecto sets it, the
// death clears it
constexpr i64 kControlIgnoreSectors = 0x40000;

// The generic actions of the turn toward a direction (0x100972A0)
constexpr i32 kGenericTurnAlerted = 0x5000002;  // the base, alerted
constexpr i32 kGenericTurnCalm = 0x6000001;  // the base, not alerted
constexpr i32 kGenericAlertedStand = 0x5000000;  // the alerted zombie's fall-back when no turn exists
constexpr f32 kTurnAngleMin = 1.0471976f;  // pi / 3: below it no turn is played
constexpr f32 kTurnQuarterAngleMax = 2.6179938f;  // 5 pi / 6: up to it the quarter turn, past it the half turn
constexpr f32 kQuarterTurn = 1.5707964f;  // pi / 2
constexpr i32 kTurnOffsetRight90 = 3;  // the generic offsets from the base: right 90, left 90, right 180, left 180
constexpr i32 kTurnOffsetLeft90 = 1;
constexpr i32 kTurnOffsetRight180 = 4;
constexpr i32 kTurnOffsetLeft180 = 2;

// The armoured zombie's m_Armored bit that its helmet sets (0x100B2D30)
constexpr u32 kArmoredWithHelmet = 1;

// The paths' link types of a puppet that lost a leg: the default and the drop links (0x10097450)
constexpr u32 kPathLinkTypesLegCut = 9;

// The spawner's policies (docs/gameplay/loot.md 6.1, 0x1009A7E7)
constexpr i32 kItemPolicyNoSpawnerItems = 0;  // m_ItemPolicy 0: no items from its spawner
constexpr i32 kItemPolicySpawnerAndDrop = 2;  // m_ItemPolicy 2: its spawner's and the drop's
constexpr i32 kVirucidePolicyRoll = 0;  // m_VirucidePolicy 0: left to the roll (0x10097840)
constexpr i32 kVirucidePolicyCarries = 1;  // 1: carries the virucide
constexpr i32 kVirucidePolicyNone = 2;  // 2: does not

// The hung zombie's rope (the take, 0x100994A0)
constexpr i64 kMdfMotion = 0x44;  // the MOTION modifier (the rope's body, the puppet's ragdoll)
constexpr i64 kMdfSkeleton = 6;  // the SKL modifier
constexpr i64 kRagdollMdfIndex = 1;  // the puppet's second MOTION modifier: its ragdoll
constexpr u32 kRagdollHeadBody = 6;  // the ragdoll's head body, where the rope is tied
constexpr f32 kRopeSleepAngularVelocity = 0.3f;  // every ragdoll body's sleep thresholds (vt+0xC8, vt+0xC0, vt+0xD0)
constexpr f32 kRopeSleepLinearVelocity = 0.3f;
constexpr f32 kRopeSleepStillDuration = 0.4f;
constexpr i64 kRopeTopBoneHash = 0xF00211B5;  // the rope skeleton's top bone

// A scripted phase converted from a spawner's entry walks at 2.0 (0x100994A0: local_b8 = 0x40000000)
constexpr f32 kSpawnedPhaseSpeed = 2.0f;

// The burn's first flinch (0x10095920): a bullet-type paf (0x100) of type 1 with one point of damage from weapon
// type 1
constexpr u32 kPafTypeFlinch = 0x101;
constexpr i32 kFlinchWeaponType = 1;
constexpr u32 kPuppetCustomFlagNoFlinch = 8;  // [I] the puppet's custom flag that suppresses the flinch

// The push of its neighbours (0x100953D0)
constexpr i64 kFilterZoneClass = 0x10001;  // SCR_AddFilter ids: the zone's class, then its ID
constexpr i64 kFilterZoneId = 0x90001;
constexpr i64 kZdeClass = 0x13;  // the zones of class 0x13
constexpr i64 kSoftColZoneId = 11;  // and ID 11 are the bodies' soft collision zones
constexpr i64 kMaxZones = 0x10;
constexpr u32 kZoneBitZombie = 4;  // the zone's custom bits: a zombie's body ...
constexpr u32 kZoneBitDeath = 8;  // ... and a dead body's (not pushed)
constexpr i32 kPushIdFront = 1;  // the puppet's pushed id 1: the part that pushes what is in front
constexpr u32 kPafTypePushFront = 0x8002;  // a push going at it
constexpr u32 kPafTypePushSide = 0x8004;
constexpr f32 kFrontVelocityMin = 0.9f;  // m/s along the direction to it for "in front"
constexpr i32 kPushWeaponType = 9;  // the boots

}  // namespace

BunnyActor::BunnyActor(const reflx::View& values) : ActorDetector(values.base("rabbids::ActorDetector"), kClassName) {
    Tuning tuning(values, kClassName);
    m_SpeedCategory = tuning.readInt("m_SpeedCategory");
    m_StartProbaIfAutoInjectorFull = tuning.readFloat("m_StartProbaIfAutoInjectorFull");
    m_StartProbaIfAutoInjectorEmpty = tuning.readFloat("m_StartProbaIfAutoInjectorEmpty");
    m_StartProbaByZombie = tuning.readFloat("m_StartProbaByZombie");
    m_Health_EasyCoef = tuning.readFloat("m_Health_EasyCoef");
    m_Health_SurvivorCoef = tuning.readFloat("m_Health_SurvivorCoef");
    m_DamageFirstAttack_Punch_EasyCoef = tuning.readFloat("m_DamageFirstAttack_Punch_EasyCoef");
    m_DamageFirstAttack_Punch_SurvivorCoef = tuning.readFloat("m_DamageFirstAttack_Punch_SurvivorCoef");
    m_ForceFirstPunch_Survivor = tuning.readBool("m_ForceFirstPunch_Survivor");
    m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Easy =
        tuning.readFloat("m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Easy");
    m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Survivor =
        tuning.readFloat("m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Survivor");
    m_SmellDistanceOffset = tuning.readFloat("m_SmellDistanceOffset");
    roamingRadius_ = tuning.readFloat("m_RoamingRadius");
    roamingRadiusAfterAttack_ = tuning.readFloat("m_RoamingRadiusAfterAttack");
    roamingCenter_ = tuning.readVec3("m_RoamingCenter");
    aggressiveRadius_ = tuning.readFloat("m_AggressiveRadius");
    normalRadius_ = tuning.readFloat("m_NormalRadius");
    distanceToLaunch_ = tuning.readFloat("m_DistanceToLaunchFirstattack");
    margeToLaunch_ = tuning.readFloat("m_MargeToLaunchFirstattack");
    avoidHeightMinGrab_ = tuning.readFloat("m_AvoidHeightMin_Grab");

    // 0x1009BF30: crouch-area and ladder attack thresholds.
    environmentGrabDistances_ = {tuning.readFloat("m_DistanceThresholdForCrouchGrab"),
                                 tuning.readFloat("m_DistanceThresholdForLadderUpGrab"),
                                 tuning.readFloat("m_DistanceThresholdForPlayerToLadderUpGrab"),
                                 tuning.readFloat("m_DistanceThresholdForLadderDownGrab"),
                                 tuning.readFloat("m_DistanceThresholdForPlayerToLadderDownGrab"),
                                 tuning.readFloat("m_DistanceThresholdForLadderGrab"),
                                 tuning.readFloat("m_DistanceThresholdForPlayerToLadderDownForMidGrab"),
                                 tuning.readFloat("m_DistanceThresholdForPlayerToLadderUpForMidGrab")};
    prepareGrabDistance_ = tuning.readFloat("m_DistanceThresholdForPrepareGrab");
    forbiddenGrabAngle_ = tuning.readFloat("m_ForbiddenGrabAngle");
    avoidHeightMinPunch_ = tuning.readFloat("m_AvoidHeightMin_Punch");
    m_DamageFirstattack_Punch = tuning.readFloat("m_DamageFirstattack_Punch");
    m_CurveToPunchFromPlayerHealth = curveGet(tuning.readKey("m_CurveToPunchFromPlayerHealth"));
    m_CurveToPunchFromPlayerHealth_Easy = curveGet(tuning.readKey("m_CurveToPunchFromPlayerHealth_Easy"));
    m_CurveToPunchFromPlayerHealth_Survivor = curveGet(tuning.readKey("m_CurveToPunchFromPlayerHealth_Survivor"));

    distanceFarSee_ = tuning.readFloat("m_DistanceFarSee");
    habituationTime_ = tuning.readFloat("m_TimeBeforeDecrementProba");
    habituationRate_ = tuning.readFloat("m_ProbaDecrementation");
    m_sleeperDetectionDistance = tuning.readFloat("m_sleeperDetectionDistance");
    m_sleeperImmediateDetectionDistance = tuning.readFloat("m_sleeperImmediateDetectionDistance");
    m_sleeperPlayerAngleMax = tuning.readFloat("m_sleeperPlayerAngleMax");
    m_SleeeperDetection_TargetLifeTime = tuning.readFloat("m_SleeeperDetection_TargetLifeTime");
    sleeperDuration_[0] = tuning.readFloat("m_SleeperDetection_MinDuration");
    sleeperDuration_[1] = tuning.readFloat("m_SleeeperDetection_MaxDuration");
    for (size_t i = 0; i < kSpeedCategoryCount; i++) {
        const reflx::View rageEntry = values.element("m_RageSettings", i);
        rageSettings_[i] = {rageEntry.f32Field("m_Radius").value_or(0.0f),
                            rageEntry.f32Field("m_TimeToEnrage").value_or(0.0f),
                            rageEntry.f32Field("m_TimeToCoolDown").value_or(0.0f),
                            rageEntry.f32Field("m_HeadshotsToEnrage").value_or(0.0f),
                            rageEntry.f32Field("m_MissedGrabsToEnrage").value_or(0.0f)};
    }

    avoidGrab_ = {tuning.readInt("m_AvoidGrabType"),         tuning.readFloat("m_AvoidDistanceMin"),
                  tuning.readFloat("m_AvoidAngleMin"),       tuning.readFloat("m_AvoidHeightMin_Grab"),
                  tuning.readFloat("m_AvoidIsPossibleTime"), tuning.readFloat("m_StartQTETime"),
                  tuning.readBool("m_DebugPrepareGrab")};
    avoidPunch_ = {tuning.readInt("m_AvoidPunchType"),
                   tuning.readFloat("m_AvoidDistanceMin_Punch"),
                   tuning.readFloat("m_AvoidAngleMin_Punch"),
                   tuning.readFloat("m_AvoidHeightMin_Punch"),
                   tuning.readFloat("m_AvoidIsPossibleTime_Punch"),
                   tuning.readFloat("m_StartQTETime_Punch"),
                   tuning.readBool("m_DebugPreparePunch")};
    prepareGrabCoolDown_ = tuning.readFloat("m_PrepareGrabCoolDownTime");
    repelCoolDown_ = tuning.readFloat("m_PrepareGrab_RepelCooldown");
    biteDamage_ = tuning.readFloat("m_DamageFirstattack");
    m_Evolve_DoorBreakCoeff = tuning.readFloat("m_Evolve_DoorBreakCoeff");  // +0x550
    prepareTurnCurve_ = curveGet(tuning.readKey("m_PrepareGrab_RotationSpeedCoeffCurve"));
    jammerPunchDamage_ = tuning.readFloat("m_JammerDamageFirstattack_Punch");
    for (size_t i = 0; i < kMeleeHitComboCount; i++)
        m_Melee_HitCombo_PercentLife[i] =
            std::bit_cast<f32>(values.keyElement("m_Melee_HitCombo_PercentLife", i).value_or(0));
    m_Armored = values.u32Field("m_Armored").value_or(0);
    m_Armored_ArmorFactor = values.f32Field("m_Armored_ArmorFactor").value_or(0.0f);
    m_Armored_HeadShotDamage = values.f32Field("m_Armored_HeadShotDamage").value_or(0.0f);
    m_Armored_HeadShotDamageMaxBeforeRemoveHelmet =
        values.f32Field("m_Armored_HeadShotDamageMaxBeforeRemoveHelmet").value_or(0.0f);
    m_RadarJammer_Enabled = tuning.readBool("m_RadarJammer_Enabled");
    specialsRead(values);  // the special types' fields (BunnyActorSpecials.cpp)

    // m_ScriptPhases (+0x5C4, 0xB0-byte entries, registration 0x1009E1B0): the data's own list, which
    // the reflection fills at the object's creation. Zombie_Actor.reflx has one entry (no
    // destination, stance 0, speed 1.5, no wait animation, checked at the destination, cut on a
    // hit); the spawner's take replaces the list (tuningTake), so only a zombie that takes no
    // tuning keeps it: the infected former survivor's (PlayerZombieSpawner mode 3)
    for (size_t i = 0, phaseCount = values.arraySize("m_ScriptPhases"); i < phaseCount; i++) {
        const reflx::View entry = values.element("m_ScriptPhases", i);
        ScriptPhase phase;

        if (const u32 destinationKey = entry.keyField("m_Move_DestObj").value_or(0))
            if (OBJ* destination = g_ai_EngineInterface->levelObjectGet(destinationKey))
                phase.destination = g_AIFunctionTable->OBJ_ObjRefGet(destination);

        phase.stance = entry.i32Field("m_stance").value_or(-1);
        phase.speed = entry.f32Field("m_Move_Speed").value_or(0.0f);

        for (size_t animIndex = 0, animCount = entry.arraySize("m_Wait_Anim"); animIndex < animCount; animIndex++)
            if (auto animation = entry.keyElement("m_Wait_Anim", animIndex)) phase.waitAnims.push_back(i32(*animation));

        phase.checkAtDestination = entry.boolField("m_Trigger_CheckAtDestination").value_or(false);
        phase.trigger = ai::Trigger(entry.structField("m_Trigger_ToCheck"));
        phase.cutAnimOnHit = entry.boolField("m_Phase_CutAnimOnHit").value_or(false);
        phase.ragdoll = entry.boolField("m_Ragdoll").value_or(false);
        m_ScriptPhases.push_back(std::move(phase));
    }

    speedCategory_ = m_SpeedCategory;

    // (m_WhichController is 0 in Zombie_Actor.reflx and the class: the default controller)
    damageable_ = true;  // +0x2F8 (0x10093625): its update dispatches its pafs
    m_takeSerumCallback = std::make_unique<InteractiveCallback>(values.structField("m_takeSerumCallback"));
    serumText_ = m_takeSerumCallback->text();
    m_Text_ExtractDoctorEye = StringStruct(values, "m_Text_ExtractDoctorEye");
    m_finishHimCallback = std::make_unique<InteractiveCallback>(values.structField("m_finishHimCallback"));  // +0x660
}

BunnyActor::~BunnyActor() {
    // 0x10093C00: its sonar entry out while registered (+0xED0, 0x101F12C0)
    if (sonar_.registered) sonar_.unregister();
}

BaseEnemy_Puppet* BunnyActor::body() const { return dynamic_cast<BaseEnemy_Puppet*>(puppet_); }

bool BunnyActor::deathClockOn() const {
    // 0x10095CC0
    if (m_RadarJammer_Enabled) return cc1_;
    if (!deadStance_) return true;
    const BaseEnemy_Puppet* enemyPuppet = body();  // vt+0xA4

    return enemyPuppet ? enemyPuppet->ragdollFull() : true;
}

void BunnyActor::corpseSet(bool cheap) {
    // 0x10095FD0: the Actor first, then stop proximity smell sound when made cheap.
    Actor::corpseSet(cheap);
    if (auto* puppet = dynamic_cast<BunnyPuppet*>(body()); cheap && puppet && puppet->smellSoundOn())
        puppet->smellSoundStop();
}

void BunnyActor::reset() {
    // 0x1009B940 -> 0x10259420 (the ActorDetector's) -> 0x10256AC0 (the Actor's) -> 0x1025CE00
    Entity::reset();
    actorReset();
    detectorReset();

    // The radar jammer's state: her teleport points' list emptied (+0xCB0..+0xCB8, 0x10293B30), the
    // damage taken since her last teleport (+0xCBC), her death's flags (+0xCC0..+0xCC3: finished,
    // searched, handled), +0xCC4 (m_Jammer_NeedBooh's copy), and her reappearance's, re-attack's and
    // flicker's times (+0xCC8..+0xCD4). The tuning's take (0x100994A0) sets them again
    jammerPoints_.clear();
    jammerDamage_ = 0.0f;
    cc1_ = false;
    jammerSearched_ = false;
    jammerDeathHandled_ = false;
    jammerNeedBooh_ = false;
    m_JammerTimeBeforeReappearingMaxRand = 0.0f;
    m_JammerTimeBeforeReAttaquingMaxRand = 0.0f;
    m_JammerTimeBetween2FlickMaxRand = 0.0f;
    jammerFlickClock_ = 0.0f;
    lethalPunch_ = false;  // +0xD2D

    // Its own state (0x1009B940's list, in its order). The death's flags: +0xE8B (decaying_, with
    // +0xE8C, the spitter's dying zone's) and +0xE8A (a scripted phase's dead stance) clear
    decaying_ = false;
    deadStance_ = false;

    // The screamer's aura's time: none (−1), and his flag for a screamer's spawn (+0xD18)
    screamerVfxIn_ = -1.0f;
    screamerSpawned_ = false;
    reviveSet(true);  // +0x2C4 set
    idleExtra_ = 1.0f;

    // The spitter's clock, its next time and its close-range latch (+0xCDC, +0xCE0, +0xCE4), and
    // the armour's helmet damage (+0x4F4). (+0xCD9, the dying zone's latch: no reader in the data)
    spitClock_ = 0.0f;
    spitIn_ = 0.0f;
    spitE4_ = false;
    m_Armored_HeadShotDamage = 0.0f;

    // The explosive's zone copy let go (+0xD28, 0x1009BA3E: its object stays); the spitter's dying
    // zone's (+0xCE8) is never made here (BunnyActorSpecials.cpp)
    explosiveZone_ = nullptr;

    // The special types: the armour (+0x4F8), the four bytes +0xD24..+0xD27 (the super zombie, the
    // evolved, the explosive and its exploded), the spitter (+0xCD8, +0xCD9), the screamer and his
    // forced scream (+0xCEC, +0xCED), the doctor (+0xD2E), the first attack (+0xD2C, set), the
    // former survivor's killed flag (+0xE7B), the screamer's maximum (+0xD20) and the climb's
    // variant (+0xE60)
    m_Armored = 0;
    superZombie_ = false;
    evolved_ = false;
    explosive_ = false;
    exploded_ = false;
    spitter_ = false;
    screamer_ = false;
    screamForced_ = false;
    doctor_ = false;
    firstAttackPunch_ = true;
    playerZombieKilled_ = false;
    screamerMax_ = 0;
    linkVariant_ = 0;

    // The screamer's clock and his next time (+0xCF0, +0xCF4), the hit flag (+0xEA8)
    screamClock_ = 0.0f;
    screamIn_ = 0.0f;
    hitReceived_ = false;
    boltLootCount_ = 0;  // +0xE90
    rage_ = 0.0f;  // +0xE40
    inRageRadius_ = false;
    sleeper_ = false;  // +0xE89 (the detector's reset restored its perception)

    // The phases' loop mode (+0xD7C, the tuning copy's m_ScriptedPhaseMode), cleared with the rest
    tuning_.scriptedPhaseMode = 0;

    // The pushed list emptied (+0xE68..+0xE70, 0x10042030) and the roam's interest point forgotten, its
    // ticket not given back (0x1009BC69)
    pushed_.clear();
    interestPoint_ = nullptr;

    // The skeleton's cache (+0xE9C, looked up afresh on each use here) and the weak point's debug
    // value (+0xEA4 = 16.0: written here and by the constructor, read by no code of the DLL), the
    // wolf trap's flag (+0xE45: no AI_WolfTrap object exists) and the sonar entry's reset (0x101F12E0:
    // the reference let go, every field back to the constructor's)
    sonar_.reset();

    // The virucide's state (0x1009BC8E..0x1009BCA1: +0xEB0, +0xEE0, +0xEE4 cleared)
    virucide_ = false;
    serumTaken_ = false;
    virucideRolled_ = false;
    m_VirucidePolicy = 0;

    // The hanged zombie's rope: its skeleton and object let go (+0xEEC, +0xEF0; the joint, +0xEF4,
    // stays: the DLL never clears it here)
    ropeSkeleton_ = nullptr;
    m_Constraint = nullptr;

    // The finishing blow's callback (+0x660), then its eye-point part (0x1009A930)
    virucideCallbackReset();
    finishHimReset();

    // The health: +0x2C0 × the difficulty's coefficient (vt+0xE0 = 0x10097500 -> 0x10255280): Easy
    // (+0xAFD) m_Health_EasyCoef, Survivor (+0xAFE) m_Health_SurvivorCoef, else 1 (BunnyActor.cpp)
    healthSet(maxHealth() * healthCoefficient(), false, true);
}

void BunnyActor::teardown() {
    // 0x10097E10
    m_takeSerumCallback->beforeDestroy();
    if (EnemyManager* enemyManager = EnemyManager::instance())
        enemyManager->unregisterEnemy(object);  // the AI manager's +0x54

    sonar_.unregister();  // 0x101F12C0
    gamerTagRemove();  // a former survivor's name tag, 0x1012FBC0
    puppetRelease();  // 0x1025C270
}

void BunnyActor::init() {
    // 0x102562C0: the Entity's init (0x1025CAA0), vt+0x104 (0x10097960: the table DAT_10366930,
    // 0x1025DE10(0xBF)), +0x2B0..+0x2B8 = −1
    Entity::init();
    behavioursInit(bunnyBehaviourTable(), kZombieBehaviourSlotCount);
}

void BunnyActor::start() {
    // 0x1009B4D0 -> 0x10256290 (the Actor's start): the Entity's (0x1025CA20), then without a
    // controller (and +0x18's gate: [I] none here) vt+0x100 (0x10095AE0: m_WhichController 0 ->
    // 0x100AFAD0), set by 0x10255990 (+0x2F0, its +4 the actor) and its vt+8 (0x100B0D40)
    Entity::start();
    if (!controller_) {
        controller_ = std::make_unique<BunnyController>(*this);
        controller_->init();
    }

    // 0x10291350: registered with the enemy manager
    if (EnemyManager* enemyManager = EnemyManager::instance()) {
        enemyManager->registerEnemy(object, type(), false);  // (+0xE7A: a player's zombie, never here)
        registered_ = true;
    }

    // Its sonar entry registered on its object (0x10006150, 0x101F10D0)
    sonar_.registerAs(object);

    // vt+0x208 (0x10095C00): behaviour 0x24 from the table (0x10092EF0), its action 0x4C when +0x2EC
    // is 1 else none, no delay (0x10091DE0); started directly (0x10253F60), the handle let go.
    // +0x2EC (vt+0xD8's setter 0x10255A10) stays 0, the constructor's: its only caller is the
    // RTS mode's AI_Spawner_Multiple (0x10239E30), which no campaign level copies.
    {
        auto delayedAction = std::make_unique<BehaviourDelayedAction>();
        delayedAction->configure(-1, 0.0f);
        BehaviourHandle handle;
        startDirect(handle, std::move(delayedAction));
    }

    // A zombie that doesn't roam drops the interest points from its capacity, unless an
    // omniscience was set (+0x3CD)
    if (roamingRadius_ <= 1e-07f && !omniscientCalled_) capacitySet(capacity_ & ~kCapacityInterestPoints, true);

    // (+0xE46 = 0: written here and read by no code of the DLL.) An explosive: not exploded (+0xD27)
    // and its zone object's copy made when it holds none (BunnyActorSpecials.cpp). A spitter
    // would make his dying zone's copy (+0xCE8, OBJ_Duplicate of m_Spitter_DyingEffectZoneObj, none
    // in the data: docs/gameplay/zombie_actor_fields.md, 0x530)
    if (explosive_) {
        exploded_ = false;
        explosiveZoneMake();
    }

    // The loot callback's modifier off (0x1009B4D0: MDF_ControlApplySet(+0xE5C's +0x20, 0)); the
    // update's loot part (lootRefresh) switches it on once the body may be searched
    if (loot_) g_AIFunctionTable->MDF_ControlApplySet(loot_->modifier, 0);

    // The items' drop (the AI manager's +0xA0, 0x102C9F40): a zombie not a previous survivor's
    // with m_ItemPolicy 0 (no items from its spawner), or any with 2 (its spawner's and the drop's),
    // registers (docs/gameplay/loot.md 6.1)
    if ((!playerZombie_ && itemPolicy_ == kItemPolicyNoSpawnerItems) || itemPolicy_ == kItemPolicySpawnerAndDrop)
        if (ItemsDropManager* dropManager = ItemsDropManager::instance()) dropManager->zombieRegister(object);

    // The virucide: rolled with no policy (+0xEE4 0, 0x10097840), else not to be rolled (+0xEE0)
    if (m_VirucidePolicy == kVirucidePolicyRoll) {
        virucideRoll();
    } else {
        virucideRolled_ = true;
    }

    // 0x100975C0: the link types its paths may take and the area masks (BunnyActorSpecials.cpp)
    linkTypesSet();
}

void BunnyActor::update1(f32 dt) {
    // 0x10094AC0 (frozen, +0x2C8: nothing; the skeleton's cache +0xE9C); the virucide rolled while
    // it hasn't been (+0xEE0, 0x10097840: the player had no inventory at the start)
    if (!virucideRolled_) virucideRoll();

    // The puppet's pushed id as the last signal pass left it (+0xA64, list 5005), −1 without one
    const BunnyPuppet* bunnyPuppet = dynamic_cast<const BunnyPuppet*>(body());
    const i32 pushedId = bunnyPuppet ? bunnyPuppet->pushedId() : -1;
    if (puppet_) {
        if (speedCategory_ == 0) speedCategory_ = i32(g_zd_Random.step() % kSpeedCategoryCount + 1u);

        // The sleeper: the puppet in category 6 or 2 (0x102720B0)
        sleeperSet(puppet_->category(kCategorySleeper) || puppet_->category(kCategoryGround));  // 0x10098940
        rageUpdate(dt);  // 0x10098430
    }

    // 0x1009A930: the eye point, the finishing blow's callback (its point, its enable) and the
    // loot's callback (+0xE5C, rabbids::AI_InteractiveObjectCallback: its bases, its modifier's
    // apply, the corpse's point), all in finishHimRefresh (BunnyActorDamage.cpp,
    // BunnyActorLoot.cpp)
    finishHimRefresh();

    // 0x10257C30: the Entity's update, then the detector when the brain asked (+0x3CC)
    actorUpdate(dt);  // 0x10253210: 0x1025B790, the pafs, the death's start
    if (run_) {
        ignoreDecay(dt);  // 0x102592E0
        perceptionUpdate(dt);  // vt+0x204 (0x10258C60)
    }

    m_finishHimCallback->callbackUpdate(dt);  // +0x660 vt+0x48 (0x1015D790)
    m_takeSerumCallback->callbackUpdate(dt);  // +0x8D0 vt+0x48
    smellSoundUpdate();  // 0x100957C0

    // Out of a push window the pushed list is forgotten; in one, push neighbours (0x100953D0).
    if (pushedId < 0)
        pushed_.clear();
    else
        pushNeighbours(pushedId);

    // The spitter's clock (+0xCDC), every zombie's; the screamer's parts (BunnyActorSpecials.cpp)
    spitClock_ = spitClock_ + dt;
    screamerUpdate(dt);
}

void BunnyActor::rageMissedGrab() {
    // 0x10098380
    const i32 index = speedCategory_ - 1 < 0 ? 0 : speedCategory_ - 1;
    const f32 missedGrabsToEnrage = rageSettings_[index].missedGrabsToEnrage;
    if (0.0f < missedGrabsToEnrage) rage_ = 1.0f / missedGrabsToEnrage + rage_;
}

void BunnyActor::deathStart() {
    // 0x10095D50
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (InterestManager* im = InterestManager::instance()) im->removeFor(ai.OBJ_ObjRefGet(object));

    // The puppet's rain attachments let go (0x10266250: the three linked objects destroyed), for every
    // zombie with a puppet (vt+0xA4): a zombie killed in the rain doesn't keep them until the decay
    if (BaseEnemy_Puppet* enemyPuppet = body()) enemyPuppet->effects().rainFxClear();

    // The super zombie's look off (0x1026AA80)
    if (superZombie_)
        if (BaseEnemy_Puppet* enemyPuppet = body()) enemyPuppet->effects().superLookStop();

    // The spitter's smoke let go (0x1026A250)
    if (spitter_)
        if (BaseEnemy_Puppet* enemyPuppet = body()) enemyPuppet->effects().spitterSmokeStop();

    // A screamer's or a screamer's spawn's aura and burst let go (0x10269D90, 0x10269D20)
    if (screamer_ || screamerSpawned_)
        if (BaseEnemy_Puppet* enemyPuppet = body()) {
            enemyPuppet->effects().screamerAuraStop();
            enemyPuppet->effects().screamBurstStop();
        }

    // The former survivor's death (+0xE7A without +0xE8A)
    if (playerZombie_ && !deadStance_ && !reviving()) playerZombieKilled();  // 0x10095D50

    // The run-time control bit that ignores the sectors cleared on its object and its puppet's
    ai.OBJ_ControlSet(object, 0, kControlIgnoreSectors);
    if (puppet_) ai.OBJ_ControlSet(puppet_->object, 0, kControlIgnoreSectors);
}

void BunnyActor::update2(f32 dt) {
    // 0x10253CB0 calls vt+0x130 before ticking the controller or behaviours.
    if (!mayThink()) return;
    if (controller_) controller_->tick(dt);  // vt+4 (0x100B2E20)
    behaviours_.update(dt);  // 0x1025DE30
}

bool BunnyActor::mayThink() const {
    // 0x10095790: the game-active bit (0x10254310 -> 0x10288E70) [I] taken as set, then
    // 0x10288DA0's NPC-allowed result, false while a playing cinematic has m_LockNPCs set
    if (!Entity::mayThink()) return false;
    if (CoopLink::guest()) return false;  // ours: a guest's zombie is the host's puppet (Rabbids/Coop/CoopLink.h)
    const PlayerManager* playerManager = PlayerManager::instance();

    return !(playerManager && playerManager->cinematicLocksNPCs());
}

void BunnyActor::update3(f32 dt) {
    // 0x10094640 -> 0x102531D0 -> 0x1025B300
#pragma clang fp contract(off)
    commandResolve();

    // 0x1009AFF0: its sonar entry, registered (+0xED0), at its object's place (+0xEC0) and detectable
    // (+0xEBC) while alive with a puppet (+0xBC's vt+0x94(0)) not in category 6 (0x102720B0)
    if (sonar_.registered) {
        sonar_.position = object->posGet();
        sonar_.detectable = 0.0f < health() && puppet_ && !puppet_->category(kCategorySleeper);
    }

    // With the first valid player (0x102DB610: a slot with a state of 0 and an actor) whose game
    // player (+0x328) is set, the distance between their objects (3D): the explosive's gas leak
    // (BunnyActorSpecials.cpp), then the jammer's torch part, every other zombie's clearing it
    // (BunnyActorSpecials.cpp)
    PlayableActor* firstPlayer = nullptr;
    if (PlayerManager* playerManager = PlayerManager::instance())
        for (int i = 0; i < int(kPlayerSlotCount) && !firstPlayer; i++)
            if (Player* slot = playerManager->slot(i); slot && slot->state == 0 && slot->actor)
                firstPlayer = slot->actor;
    if (!firstPlayer || !firstPlayer->player()) return;

    const Gear::Vec3 zombiePosition = object->posGet();
    const Gear::Vec3 playerPosition = firstPlayer->object->posGet();
    const f32 dy = zombiePosition.y - playerPosition.y;
    const f32 distance =
        std::sqrt((zombiePosition.x - playerPosition.x) * (zombiePosition.x - playerPosition.x) + dy * dy +
                  (zombiePosition.z - playerPosition.z) * (zombiePosition.z - playerPosition.z));

    if (!explosive_ || !CoopLink::replicaDead(*this)) gasLeakUpdate(distance);
    jammerTorchUpdate(*firstPlayer, distance, dt);

    // The former survivor's name tag (BunnyActorDamage.cpp)
    gamerTagUpdate(*firstPlayer, dt);
}

void BunnyActor::controllerForget() {
    // (0x10258AA0's +0x2F0 vt+0xC: 0x100B22E0)
    if (controller_) controller_->pointForget();
}

void BunnyActor::sleeperSet(bool on) {
    // 0x10098940
    if (sleeper_ == on) return;
    f32 life;
    if (!on) {
        if (m_DetectorType != kDetectorTypeOmniscient) {
            m_DetectorType = savedType_;  // 0x10258A40
            capacitySet(savedCapacity_, true);  // 0x10258BC0
        }

        life = savedLifeTime_;
        m_detectionDistance = savedDistance_;
    } else {
        m_DetectorType = kDetectorTypeSleeper;
        m_detectionDistance = m_sleeperDetectionDistance;
        if (capacity_ != 0) capacitySet(kCapacitySleeper, true);
        life = m_SleeeperDetection_TargetLifeTime;
    }

    m_targetLifeTime = life;
    hasMemory_ = 0.0f <= life;
    const f32 half = life * 0.5f;
    recheck_ = half - 1.0f < 0.0f ? half : 1.0f;
    sleeper_ = on;
}

void BunnyActor::rageRadiusSet(f32 distance) {
    // 0x10098400
    const i32 index = speedCategory_ - 1 > 0 ? speedCategory_ - 1 : 0;
    inRageRadius_ = distance < rageSettings_[index].radius;
}

void BunnyActor::rageUpdate(f32 dt) {
    // 0x10098430
#pragma clang fp contract(off)
    const bool run = puppet_->category(kCategoryRage);
    if (speedCategory_ == 1) {
        rage_ = 0.0f;
    } else if (speedCategory_ == 3) {
        rage_ = 1.0f;
    } else if (rage_ < 1.0f) {
        const i32 index = speedCategory_ - 1 > 0 ? speedCategory_ - 1 : 0;
        const Rage& settings = rageSettings_[index];
        if (inRageRadius_ && 0.0f < settings.timeToEnrage)
            rage_ = dt / settings.timeToEnrage + rage_;
        else if (!inRageRadius_ && 0.0f < settings.timeToCoolDown)
            rage_ = rage_ - dt / settings.timeToCoolDown;

        if (run) rage_ = 1.0f;

        f32 clamped = rage_;
        if (rage_ < 0.0f) clamped = 0.0f;
        if (1.0f - rage_ < 0.0f) clamped = 1.0f;
        rage_ = clamped;
    }

    // At full rage and not running yet, from category 0: the run's category (0x1B), kept as the
    // puppet's forced one (+0xACC)
    if (rage_ == 1.0f && !run && puppet_->category(kCategoryUpright)) {
        puppet_->categorySet(kCategoryRage);
        if (auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(puppet_))
            bunnyPuppet->forcedCategorySet(puppet_->categoryCurrent());
    }
}

bool BunnyActor::attacking() const {
    // 0x10097A00 (m_WhichController is 0: the default controller)
    return controller_ && controller_->grabberHeld();
}

bool BunnyActor::runningRage() const {
    // 0x100983C0: the rage full, or the puppet in the run's category
    if (1.0f <= rage_) return true;
    return puppet_ && puppet_->category(kCategoryRage);
}

i32 BunnyActor::turnGeneric(Gear::Vec3 direction, bool alerted, f32* turn, f32* angle) const {
    // 0x100972A0
    const Puppet* bodyPuppet = puppet_;
    if (!bodyPuppet) return -1;
    const i32 base = alerted ? kGenericTurnAlerted : kGenericTurnCalm;
    *turn = 0.0f;
    *angle = 0.0f;
    const Gear::Vec3 up = object->bankingGet();  // vt+0x34
    const Gear::Vec3 sight = object->sightGet();  // vt+0x2C
    const f32 signedAngle = vecAngle(direction, sight, up);  // 0x10300540

    *angle = signedAngle;
    i32 generic = base;
    if (kTurnAngleMin < std::fabs(signedAngle)) {
        const bool positive = 0.0f <= signedAngle;
        i32 offset;
        if (std::fabs(signedAngle) <= kTurnQuarterAngleMax) {
            offset = positive ? kTurnOffsetRight90 : kTurnOffsetLeft90;
            *turn = positive ? kQuarterTurn : -kQuarterTurn;
        } else {
            offset = positive ? kTurnOffsetRight180 : kTurnOffsetLeft180;
            *turn = positive ? kPi : -kPi;
        }

        generic = base + offset;
        if (bodyPuppet->genericLookup(generic) == -1) {  // 0x10273020
            *turn = 0.0f;
            generic = base;
        }
    }

    if (alerted && bodyPuppet->genericLookup(generic) == -1) generic = kGenericAlertedStand;
    if (bodyPuppet->genericLookup(generic) == -1) generic = -1;
    return generic;
}

bool BunnyActor::forcePunch(bool lethal) const {
    // 0x100B2D30: a grab needs the first attack done (or Survivor without
    // m_ForceFirstPunch_Survivor), a jammer's punch lethal, an
    // explosive's m_Explosif_CanGrab and a helmeted armored zombie's m_Armored_CanGrab
    // (docs/gameplay/zombie_types.md 4.5, 6.1)
    const bool survivorNoForce = profileSurvivor() && !m_ForceFirstPunch_Survivor;  // 0x101BD280, +0xBFC
    const bool grabAllowed = (survivorNoForce || !firstAttackPunch_) && (!m_RadarJammer_Enabled || lethal) &&
                             (!explosive_ || m_Explosif_CanGrab) &&
                             (!(m_Armored & kArmoredWithHelmet) || m_Armored_CanGrab);

    return !grabAllowed;
}

void BunnyActor::roamingCenterReset() {
    // 0x10097810
    roamingCenter_ = object->posGet();
}

void BunnyActor::roam() {
    // 0x10096480: a point in the disc m_RoamingRadius around m_RoamingCenter (the random table: the
    // radius's share, then the angle in [−π, π)), kept when a path to it computes, or the interest
    // point near it that the zombie goes to instead (docs/gameplay/zombies.md 5.11)
#pragma clang fp contract(off)
    const f32 radius = g_zd_RandomTable.next() * roamingRadius_;
    const f32 angle = g_zd_RandomTable.next() * kTwoPi - kPi;
    const Gear::Vec3 target{std::cos(angle) * radius + roamingCenter_.x, std::sin(angle) * radius + roamingCenter_.y,
                            roamingCenter_.z};
    navigation::Path* path = g_navigation_Interface ? g_navigation_Interface->pathNew() : nullptr;

    if (!path) {
        roamValid_ = false;
        return;
    }

    navigation::PathRequest request;  // 0x10093AF0 (radius 5, partial)
    request.start = object->posGet();
    request.dest = target;
    request.layer = pathFindLayer();  // +0x220
    request.areaMask = pathAreaMask();  // vt+0xF4
    request.linkTypeLow = pathLinkTypes() | 1u;  // vt+0xF0 | 1
    if (path->compute(&request) == 0) {
        // An interest point near it (InterestManager 0x10295C80, the one the last roam took given
        // back first, 0x10295B60, and not picked again)
        Gear::Vec3 listed;
        InterestManager* interest = InterestManager::instance();  // (DAT_1038D7B4 + 0x50, not tested)
        InterestPoint* point = interest ? interest->pointNearest(target, &listed, interestPoint_) : nullptr;

        if (interestPoint_) {
            if (OBJ* previous = g_AIFunctionTable->SCR_ObjRefResolve(interestPoint_))
                if (InterestPoint* given = instanceOf<InterestPoint>(previous)) given->ticketGive();
            interestPoint_ = nullptr;
        }

        if (point) {
            // Go there, and wait its m_WaitingTime facing its sight (0x10258BE0)
            point->ticketTake();  // 0x10295B70
            roamPointSet(point->object->posGet());
            Gear::Vec3 sight;
            g_AIFunctionTable->OBJ_SightGet(point->object, &sight);
            waitSet(true, point->waitingTime(), sight);
            interestPoint_ = g_AIFunctionTable->OBJ_ObjRefGet(point->object);
        } else {
            roamPointSet(target);
        }
    } else {
        roamValid_ = false;
    }

    path->release();
}

Gear::Vec3 BunnyActor::eye() const {
    // vt+0x5C (0x100534E0): the puppet's vt+0xF0 (0x1008D630, the head's cached position)
    if (const BaseEnemy_Puppet* enemyPuppet = body()) return enemyPuppet->headPosition();
    return object->posGet();
}

f32 BunnyActor::maxSpeed() const {
    // vt+0x64 (0x10097490 -> the puppet's vt+0xA4)
    BaseEnemy_Puppet* enemyPuppet = body();
    return enemyPuppet ? enemyPuppet->maxSpeed() : 0.0f;
}

u32 BunnyActor::pathLinkTypes() const {
    // 0x10097450
    const u32 types = Actor::pathLinkTypes();  // 0x10255110
    if (const BaseEnemy_Puppet* enemyPuppet = body(); enemyPuppet && enemyPuppet->effects().legCut())
        return kPathLinkTypesLegCut;

    return types;
}

bool BunnyActor::blocked(bool walls, bool actors, bool strict) const {
    // vt+0x17C (0x100974B0 -> the puppet's 0x100CF140)
    const BaseEnemy_Puppet* enemyPuppet = body();
    return enemyPuppet && enemyPuppet->blocked(walls, actors, strict);
}

void BunnyActor::tuningTake(const ZombiTunning& tuning) {
    // 0x100994A0 (0x10094350 copies the tuning to +0xD30)
    tuning_ = tuning;
    speedCategory_ = tuning.speedCategory;  // +0x46C
    if (0.0f < tuning.sleeperWakeDistance)
        m_sleeperDetectionDistance = tuning.sleeperWakeDistance - m_sleeperImmediateDetectionDistance < 0.0f
                                         ? m_sleeperImmediateDetectionDistance
                                         : tuning.sleeperWakeDistance;
    roamingRadius_ = tuning.roamingRadius;  // +0xC10
    armouredTake(tuning);  // the tank's and the armored zombie's blocks (BunnyActorSpecials.cpp)
    savedCapacity_ = tuning.perceptionCapacity;  // +0x3D8
    capacitySet(tuning.perceptionCapacity, true);  // 0x10258BC0
    omniscientSet(tuning.omniscient, -1.0f);  // vt+0x150
    if (tuning.ignoreSecto) {
        g_AIFunctionTable->OBJ_ControlSet(object, kControlIgnoreSectors, 0);
        if (puppet_) g_AIFunctionTable->OBJ_ControlSet(puppet_->object, kControlIgnoreSectors, 0);
    }

    m_KeepCadaver = tuning.keepCadaver;  // +0x234

    // The radar jammer, explosive, spitter, evolved, super, (stuck), screamer zombies' and the
    // doctor's blocks (BunnyActorSpecials.cpp; docs/gameplay/zombie_types.md)
    specialsTake(tuning);

    // The scripted phases (m_ScriptPhases, +0x5C4): with m_ScriptedPhase 0 and a stance, one phase
    // {Stance, [Animation], m_Ragdoll}; else convert every 0xA0-byte spawner entry to
    // a 0xB0-byte actor entry, with speed 2.0 and the single wait animation in its list.
    // (0x100994A0: the list is emptied only where it's rebuilt: with m_ScriptedPhase 0 and a stance
    // other than -1, or with m_ScriptedPhase 1; a stance of −1 leaves the data's own list, which
    // no spawner of the data has: its stances are 0 and up)
    if (tuning.scriptedPhase == 0) {
        if (tuning.stance != -1) {
            m_ScriptPhases.clear();
            ScriptPhase phase;
            phase.stance = tuning.stance;
            if (tuning.animation != -1) phase.waitAnims.push_back(tuning.animation);
            phase.ragdoll = tuning.ragdoll;
            m_ScriptPhases.push_back(phase);
        }
    } else {
        m_ScriptPhases.clear();
        for (const auto& source : tuning.scriptedPhases) {
            ScriptPhase phase;
            if (source.destination)
                if (OBJ* destination = g_ai_EngineInterface->levelObjectGet(source.destination))
                    phase.destination = g_AIFunctionTable->OBJ_ObjRefGet(destination);

            phase.stance = source.stance;
            phase.speed = kSpawnedPhaseSpeed;  // 0x100994A0: local_b8 = 0x40000000
            phase.waitAnims.push_back(source.animation);
            phase.checkAtDestination = source.checkAtDestination;
            phase.trigger = source.trigger;
            phase.cutAnimOnHit = source.cutAnimOnHit;
            phase.ragdoll = source.ragdoll;
            m_ScriptPhases.push_back(std::move(phase));
        }
    }

    // The rope (m_Constraint, +0xDD4: the hung zombie's): every ragdoll body's sleep thresholds
    // lowered (angular 0.3, linear 0.3, still 0.4 s), the last rope's joint released (vt+0x70),
    // then a point-to-point joint (vt+0x5C) from the rope's MOTION body 0 at its origin to the
    // ragdoll's head (body 6) at (m_ConstraintLength, 0, 0) in it (+0xEF4); the rope's object kept
    // (+0xEF0, 0x1002F9A0) and handed to the body (0x1008D940), which keeps the rope on its neck
    // after the physics (0x100867A0); the rope's skeleton (+0xEEC) with its top bone (0xF00211B5)
    // at the rope's origin (SKL_GlobalTranslationSet). Between the joint and the rope's object: the
    // loot callback's enter (+0x68) and exit (+0x2D8) given the water search's generics 0x1000027
    // and 0x1000028 (vt+0xFC, the saved action), so a hung body is searched with the arms reaching up
    // (the head's cut gives the ordinary 0x1000008 / 0x1000009 back, BunnyActorDamage.cpp)
    if (OBJ* rope = tuning.constraint ? g_ai_EngineInterface->levelObjectGet(tuning.constraint) : nullptr) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (MDF* ropeMotion = ai.OBJ_MDFGet(rope, kMdfMotion, 0); ropeMotion && puppet_) {
            physics::Interface& physicsInterface = *g_physics_Interface;
            physics::Body* ropeTop = physicsInterface.entityGet(ropeMotion)->bodyGet(0);
            physics::Entity* ragdoll =
                physicsInterface.entityGet(ai.OBJ_MDFGet(puppet_->object, kMdfMotion, kRagdollMdfIndex));
            physics::Body* head = ragdoll->bodyGet(kRagdollHeadBody);
            const u32 bodyCount = ragdoll->bodyCountGet();

            for (u32 i = 0; i < bodyCount; i++) {
                physics::Body* ragdollBody = ragdoll->bodyGet(i);
                ragdollBody->sleepingAngularVelocitySet(kRopeSleepAngularVelocity);  // vt+0xC8
                ragdollBody->sleepingLinearVelocitySet(kRopeSleepLinearVelocity);  // vt+0xC0
                ragdollBody->sleepingStillDurationSet(kRopeSleepStillDuration);  // vt+0xD0
            }

            const Gear::Vec3 onTop{0.0f, 0.0f, 0.0f};
            const Gear::Vec3 onHead{tuning.constraintLength, 0.0f, 0.0f};
            if (rope_) {
                physicsInterface.jointRelease(rope_);
                rope_ = nullptr;
            }

            rope_ = physicsInterface.pointToPointCreate("Hung zombie rope constraint", ropeTop, head, &onTop, &onHead);
            if (loot_) loot_->hangedBodySet();  // +0xE5C's +0x68 / +0x2D8, vt+0xFC (0x1000027 / 0x1000028)
            m_Constraint = rope;
            if (auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(body())) bunnyPuppet->ropeSet(rope);  // vt+0xA4

            ropeSkeleton_ = ai.OBJ_MDFGet(rope, kMdfSkeleton, 0);
            if (ropeSkeleton_) {
                const Gear::Vec3 at = rope->posGet();  // vt+0x18
                ai.SKL_GlobalTranslationSet(ropeSkeleton_, kRopeTopBoneHash, &at);
            }
        }
    }

    // m_VirucidePolicy into +0xEE4: 1 carries the virucide (+0xEB0), 2 doesn't, 0 leaves it to the
    // roll (0x1009A7E7). A screamer's spawn (+0xD18) with a
    // body: the screamer's aura (CharacterVFX 0x10269D50) for m_SpawnedFromScreamer_TimeWithVFX
    // (+0xD1C = +0x584). Then m_Offset (the tuning's +0x100, the copy's +0xE30..+0xE38) into the
    // loot callback's enter (+0x17C) and exit (+0x3EC) m_PositionGlobal, when any of its three is
    // above 1e-7 (the ordinary spawner has 0; SPW_ZombieDeadScreen has 1.25 up). Those are the
    // callbacks' points, not the puppet's (0x100986E0 writes the same two)
    m_VirucidePolicy = tuning.virucidePolicy;
    if (m_VirucidePolicy == kVirucidePolicyCarries) {
        virucide_ = true;
        scannerLog(8, object, 1);  // (tools)
    } else if (m_VirucidePolicy == kVirucidePolicyNone)
        virucide_ = false;

    if (screamerSpawned_)
        if (BaseEnemy_Puppet* enemyPuppet = body()) {
            enemyPuppet->effects().screamerAuraStart();
            screamerVfxIn_ = m_SpawnedFromScreamer_TimeWithVFX;
        }

    if (loot_ && (1e-07f < std::fabs(tuning.offset.x) || 1e-07f < std::fabs(tuning.offset.y) ||
                  1e-07f < std::fabs(tuning.offset.z)))
        loot_->pointOffsetSet(tuning.offset);  // 0x100986E0

    // 0x100975C0: the link types, an evolved or super zombie's included
    linkTypesSet();

    // The health, as the reset's (0x10097500 with +0x2C0 × the coefficient, 0x100994A0's end)
    healthSet(maxHealth() * healthCoefficient(), false, true);
}

// The old bunny_actor_sound.cpp was not on the -ffp-contract=off list: its sum of squares is fused, as the DLL's.
#pragma clang fp contract(on)
void BunnyActor::smellSoundUpdate() {
    // 0x100957C0: no animation request. Sound kit item 6 follows this puppet while a living
    // player is close and the actor has no perceived stimulus. Dead actors also use this path.
    auto* puppet = dynamic_cast<BunnyPuppet*>(body());
    if (!puppet) return;

    const bool playing = puppet->smellSoundOn();
    const u32 stimulus = health() > 0.0f ? perceived() : 0;
    PlayerManager* manager = PlayerManager::instance();
    const PlayableActor* first = nullptr;

    for (u32 i = 0; manager && i < kPlayerSlotCount; i++) {
        const Player* slot = manager->player(i);
        if (slot && slot->state == 0 && slot->actor) {
            first = slot->actor;
            break;
        }
    }

    if (first && stimulus == 0) {
        const f32 range = first->smellDistance() + (playing ? m_SmellDistanceOffset : 0.0f);
        const Gear::Vec3 at = object->posGet();
        for (u32 i = 0; i < kPlayerSlotCount; i++) {
            const Player* slot = manager->player(i);

            // 0x1019A350 tests the player's health, not its camera or head-health field.
            if (!slot || slot->state != 0 || !slot->actor || slot->actor->health() <= 0.0f) continue;
            const Gear::Vec3 delta = slot->actor->object->posGet() - at;
            const f32 distance = std::sqrt((delta.y * delta.y + delta.x * delta.x) + delta.z * delta.z);
            if (distance < range) {
                if (!playing) puppet->smellSoundStart();
                return;
            }
        }
    }

    if (playing) puppet->smellSoundStop();
}
#pragma clang fp contract(off)

// rabbids::BunnyActor's stuck zombie (docs/gameplay/zombie_types.md 10): the take's flag and type.
// Its brain is the controller's state 9 (BunnyController.cpp), its maps the puppet's
// (BunnyPuppet.cpp).
void BunnyActor::stuckSet(bool on, i32 type) {
    // 0x10099340: +0xE78 and +0xE74 set for every zombie; a stuck one walks (speed category 1,
    // +0x46C) without rage (+0xE40), and its body (vt+0xA4) has no ragdoll (+0x44) and its type's
    // map (another type: none)
    stuck_ = on;
    stuckType_ = type;
    if (!on) return;
    speedCategory_ = 1;
    rage_ = 0.0f;
    BaseEnemy_Puppet* enemyPuppet = body();
    if (!enemyPuppet) return;
    enemyPuppet->ragdollAuthorizeSet(false);  // +0x44 m_bAuthorizeRagdoll

    auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(enemyPuppet);
    if (!bunnyPuppet) return;

    // The stuck zombie's type: 1 and 3 under a counter, 2 under a shutter (BunnyActor.h)
    if (type == 1)
        bunnyPuppet->stuckMap1Set();  // 0x10086AE0
    else if (type == 2)
        bunnyPuppet->stuckMap2Set();  // 0x10086F50
    else if (type == 3)
        bunnyPuppet->stuckMap3Set();  // 0x10087060
}

bool BunnyActor::deathCounting() const {
    // 0x10096010: base death clock, then the previous survivor's killed flag and empty loot.
    if (!Actor::deathCounting()) return false;
    if (!playerZombie_) return true;
    const auto* loot = instanceOf<AI_InteractiveObjectCallback>(object);  // 0x10093150

    return playerZombieKilled_ && (!loot || loot->entryCount() == 0);
}

void BunnyActor::deactivated() {
    // vt+0xBC (0x10097D80). [I] +0x18's optional gate (its vt+8 must hold for the destruction, none
    // by default: docs/deviations.md T203) has no host representation: the null-gate path.
    Actor::deactivated();  // 0x10255420
    if (!(health() <= 0.0f) || !deathCounting()) return;
    if (EnemyManager* enemyManager = EnemyManager::instance())
        enemyManager->unregisterEnemy(object);  // the AI manager's +0x54

    sonar_.unregister();  // 0x101F12C0
    if (EntityManager* entityManager = EntityManager::instance()) entityManager->destroyAdd(this);  // 0x102A7010
}

bool BunnyActor::decayAllowed() const {
    // 0x10095C40: Actor's released flag and no active finish/loot/serum interaction.
    return Actor::decayAllowed() && (!m_finishHimCallback || !m_finishHimCallback->inUse()) &&
           !m_takeSerumCallback->inUse() && (!loot_ || !loot_->enterCallback().inUse());
}

void BunnyActor::decayStart() {
    // 0x10095F60: mark +0xE8B, then the enemy puppet's CharacterVFX.
    decaying_ = true;
    if (auto* enemyPuppet = body()) enemyPuppet->effects().decayStart();
}

// rabbids::BunnyActor's difficulty values: the numbers a zombie takes from the profile's Easy
// ("Chicken") or Survivor byte, or Normal when neither is set (docs/gameplay/zombies.md 2.4, 4.4).
// Each is one small function of the DLL that tests 0x101BD080 (Easy, SM+0xAFD) and, when it is clear,
// 0x101BD280 (Survivor, SM+0xAFE); Rabbids/Save/SaveManager/SaveManager.h has both readers.
f32 BunnyActor::healthCoefficient() const {
    // 0x100967E0
    if (profileEasy()) return m_Health_EasyCoef;  // +0xBE0
    if (profileSurvivor()) return m_Health_SurvivorCoef;  // +0xBF4
    return 1.0f;
}

f32 BunnyActor::punchDamage() const {
    // 0x10096730
    f32 coefficient = 1.0f;
    if (profileEasy())
        coefficient = m_DamageFirstAttack_Punch_EasyCoef;  // +0xBE4
    else if (profileSurvivor())
        coefficient = m_DamageFirstAttack_Punch_SurvivorCoef;  // +0xBF8

    return m_DamageFirstattack_Punch * coefficient;  // +0xBC8
}

MathCurve* BunnyActor::punchCurve() const {
    // 0x100B3160, at the engage decision's roll
    if (profileEasy()) return m_CurveToPunchFromPlayerHealth_Easy;  // +0xBD8
    if (profileSurvivor()) return m_CurveToPunchFromPlayerHealth_Survivor;  // +0xBEC
    return m_CurveToPunchFromPlayerHealth;  // +0xBD0
}

f32 BunnyActor::helmetMax() const {
    // 0x10260200
    if (profileEasy()) return m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Easy;  // +0xBE8
    if (profileSurvivor()) return m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Survivor;  // +0xC00
    return m_Armored_HeadShotDamageMaxBeforeRemoveHelmet;  // +0x4F0
}

void BunnyActor::burnStart(const DamageInfo& paf, bool quiet) {
    // 0x10095920: the initial one-point flinch is suppressed for explosion rolls,
    // armour, crossings and incompatible poses. It is a direct reaction, not a
    // second queued hit (0x10010500 constructs the local paf).
    if (!burn_.null()) return;
    Puppet* kindPuppet = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    if (!quiet && !m_Armored && healthOf(false) > 1 && !crossing(false) && kindPuppet &&
        !(kindPuppet->customFlags() & kPuppetCustomFlagNoFlinch) && !kindPuppet->category(kCategoryNoFlinch) &&
        !kindPuppet->category(kCategoryGround) && !kindPuppet->category(kCategoryClimbing) &&
        canDo(kBehaviourHitReaction, false)) {
        DamageInfo flinch;
        flinch.target = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
        flinch.type = kPafTypeFlinch;
        flinch.damage = 1;
        flinch.dir = paf.dir;
        flinch.pos = paf.pos;
        flinch.sender = paf.sender;
        flinch.weaponType = kFlinchWeaponType;
        flinch.parts.emplace_back();  // 0x1001D380(0), appended by 0x10010500

        auto reaction = std::make_unique<BehaviourHitReaction>();
        reaction->initHit(flinch, false);
        BehaviourHandle handle;
        startDirect(handle, std::move(reaction));
    }

    Actor::burnStart(paf, quiet);
}

// rabbids::BunnyActor's push of its neighbours (0x100953D0): a zombie in a push reaction's window
// (its puppet's list-5005 signal, BunnyPuppet::signals) pushes the zombies its body runs into, so a
// shove knocks the zombie behind into a stagger too. docs/gameplay/melee.md 5.4.
#pragma clang fp contract(off)
void BunnyActor::pushNeighbours(i32 id) {
    // 0x100953D0: the puppet's soft collision zone (vt+0xA4 -> vt+0xE0 -> +4)
    BaseEnemy_Puppet* enemyPuppet = body();
    MDF* zone = enemyPuppet ? enemyPuppet->softColGet()->zone() : nullptr;
    if (!zone) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 pushVelocity = velocity();  // vt+0x70: the puppet's velocity (vt+0xB0)
    const Gear::Vec3 ownPosition = enemyPuppet->object->posGet();

    // The zones of class 0x13 and ID 11 (the other bodies' soft collision zones) the zone overlaps
    ai.SCR_AddFilter(kFilterZoneClass, kZdeClass, 0, 0, 0);
    ai.SCR_AddFilter(kFilterZoneId, kSoftColZoneId, 0, 0, 0);
    MDF* zones[kMaxZones];
    const i64 zoneCount = ai.ZDE_OverlapSnPBvBvGetAllMdf(zone, zones, kMaxZones);
    for (i64 i = 0; i < zoneCount; i++) {
        // A zombie's (custom bit 4) living body's (not bit 8, the death's) zone, its object not
        // pushed yet in this window
        const u32 bits = u32(ai.ZDE_CustomBitsGet(zones[i]));
        OBJ* other = ai.MDF_OwnerGet(zones[i]);
        if ((bits & kZoneBitDeath) != 0 || (bits & kZoneBitZombie) == 0 || !other) continue;

        bool alreadyPushed = false;
        for (OBJRef* reference : pushed_)
            if (ai.SCR_ObjRefResolve(reference) == other) {
                alreadyPushed = true;
                break;
            }
        if (alreadyPushed) continue;

        // The direction to it; front when the velocity along it is above 0.9 (m/s)
        const Gear::Vec3 otherPosition = other->posGet();
        const f32 dx = otherPosition.x - ownPosition.x;
        const f32 dy = otherPosition.y - ownPosition.y;
        const f32 dz = otherPosition.z - ownPosition.z;
        const f32 inverseLength = 1.0f / std::sqrt((dy * dy + dx * dx) + dz * dz);
        const Gear::Vec3 direction{inverseLength * dx, inverseLength * dy, inverseLength * dz};
        const bool front = kFrontVelocityMin <
                           (pushVelocity.y * direction.y + pushVelocity.x * direction.x) + pushVelocity.z * direction.z;

        pushed_.push_back(ai.OBJ_ObjRefGet(other));  // (0x10006150)

        // 0x10010780: to its rank-0 modifier, 0x8002 in the id-1 part going at it, else 0x8004;
        // damage 1, no impulse, from this zombie, at its body's position, weapon type 9, one empty
        // record (0x1001D380(0))
        const u32 pafType = (id == kPushIdFront && front) ? kPafTypePushFront : kPafTypePushSide;
        pafMessageSend(ai.OBJ_MdfByRankGet(other, 0), pafType, direction, 1.0f, 0.0f, this, ownPosition,
                       kPushWeaponType, 0, 0, DamageInfoBodyPart{}, nullptr);
    }
}

}  // namespace Rabbids
