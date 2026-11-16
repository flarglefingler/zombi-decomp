#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"

#include <bit>
#include <cmath>

#include "Rabbids/Flow/flow_log.h"
#include "Gear/Logging/Log.h"
#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Save/SaveManager/profile_difficulty.h"
#include "Rabbids/Gameplay/Loot/ItemsDropManager.h"
#include "Rabbids/Zombies/EnemyManager.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Zombies/InterestManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Weapons/DamageInfo.h"

// BunnyActor (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   bunny_actor.cpp                    (no class of its own)
//   bunny_actor_sound.cpp              (no class of its own)
//   bunny_actor_stuck.cpp              (no class of its own)
//   bunny_actor_decay.cpp              (no class of its own)
//   bunny_actor_difficulty.cpp         (no class of its own)
//   bunny_actor_burn.cpp               (no class of its own)
//   bunny_actor_push.cpp               (no class of its own)

namespace Rabbids {

BunnyActor::BunnyActor(const reflx::View& values) : ActorDetector(values.base("rabbids::ActorDetector"), kClassName) {
    Tuning t(values, kClassName);
    m_SpeedCategory = t.i("m_SpeedCategory");
    m_StartProbaIfAutoInjectorFull = t.f("m_StartProbaIfAutoInjectorFull");
    m_StartProbaIfAutoInjectorEmpty = t.f("m_StartProbaIfAutoInjectorEmpty");
    m_StartProbaByZombie = t.f("m_StartProbaByZombie");
    m_Health_EasyCoef = t.f("m_Health_EasyCoef");
    m_Health_SurvivorCoef = t.f("m_Health_SurvivorCoef");
    m_DamageFirstAttack_Punch_EasyCoef = t.f("m_DamageFirstAttack_Punch_EasyCoef");
    m_DamageFirstAttack_Punch_SurvivorCoef = t.f("m_DamageFirstAttack_Punch_SurvivorCoef");
    m_ForceFirstPunch_Survivor = t.b("m_ForceFirstPunch_Survivor");
    m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Easy = t.f("m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Easy");
    m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Survivor =
        t.f("m_Armored_HeadShotDamageMaxBeforeRemoveHelmet_Survivor");
    m_SmellDistanceOffset = t.f("m_SmellDistanceOffset");
    roamingRadius_ = t.f("m_RoamingRadius");
    roamingRadiusAfterAttack_ = t.f("m_RoamingRadiusAfterAttack");
    roamingCenter_ = t.v("m_RoamingCenter");
    aggressiveRadius_ = t.f("m_AggressiveRadius");
    normalRadius_ = t.f("m_NormalRadius");
    distanceToLaunch_ = t.f("m_DistanceToLaunchFirstattack");
    margeToLaunch_ = t.f("m_MargeToLaunchFirstattack");
    avoidHeightMinGrab_ = t.f("m_AvoidHeightMin_Grab");

    // 0x1009BF30: crouch-area and ladder attack thresholds.
    environmentGrabDistances_ = {t.f("m_DistanceThresholdForCrouchGrab"),
                                 t.f("m_DistanceThresholdForLadderUpGrab"),
                                 t.f("m_DistanceThresholdForPlayerToLadderUpGrab"),
                                 t.f("m_DistanceThresholdForLadderDownGrab"),
                                 t.f("m_DistanceThresholdForPlayerToLadderDownGrab"),
                                 t.f("m_DistanceThresholdForLadderGrab"),
                                 t.f("m_DistanceThresholdForPlayerToLadderDownForMidGrab"),
                                 t.f("m_DistanceThresholdForPlayerToLadderUpForMidGrab")};
    prepareGrabDistance_ = t.f("m_DistanceThresholdForPrepareGrab");
    forbiddenGrabAngle_ = t.f("m_ForbiddenGrabAngle");
    avoidHeightMinPunch_ = t.f("m_AvoidHeightMin_Punch");
    m_DamageFirstattack_Punch = t.f("m_DamageFirstattack_Punch");
    m_CurveToPunchFromPlayerHealth = curveGet(t.key("m_CurveToPunchFromPlayerHealth"));
    m_CurveToPunchFromPlayerHealth_Easy = curveGet(t.key("m_CurveToPunchFromPlayerHealth_Easy"));
    m_CurveToPunchFromPlayerHealth_Survivor = curveGet(t.key("m_CurveToPunchFromPlayerHealth_Survivor"));

    distanceFarSee_ = t.f("m_DistanceFarSee");
    habituationTime_ = t.f("m_TimeBeforeDecrementProba");
    habituationRate_ = t.f("m_ProbaDecrementation");
    m_sleeperDetectionDistance = t.f("m_sleeperDetectionDistance");
    m_sleeperImmediateDetectionDistance = t.f("m_sleeperImmediateDetectionDistance");
    m_sleeperPlayerAngleMax = t.f("m_sleeperPlayerAngleMax");
    m_SleeeperDetection_TargetLifeTime = t.f("m_SleeeperDetection_TargetLifeTime");
    sleeperDuration_[0] = t.f("m_SleeperDetection_MinDuration");
    sleeperDuration_[1] = t.f("m_SleeeperDetection_MaxDuration");
    for (size_t i = 0; i < 3; i++) {
        const reflx::View r = values.element("m_RageSettings", i);
        rageSettings_[i] = {r.f32Field("m_Radius").value_or(0.0f), r.f32Field("m_TimeToEnrage").value_or(0.0f),
                            r.f32Field("m_TimeToCoolDown").value_or(0.0f),
                            r.f32Field("m_HeadshotsToEnrage").value_or(0.0f),
                            r.f32Field("m_MissedGrabsToEnrage").value_or(0.0f)};
    }

    avoidGrab_ = {t.i("m_AvoidGrabType"),       t.f("m_AvoidDistanceMin"),    t.f("m_AvoidAngleMin"),
                  t.f("m_AvoidHeightMin_Grab"), t.f("m_AvoidIsPossibleTime"), t.f("m_StartQTETime"),
                  t.b("m_DebugPrepareGrab")};
    avoidPunch_ = {t.i("m_AvoidPunchType"),       t.f("m_AvoidDistanceMin_Punch"),    t.f("m_AvoidAngleMin_Punch"),
                   t.f("m_AvoidHeightMin_Punch"), t.f("m_AvoidIsPossibleTime_Punch"), t.f("m_StartQTETime_Punch"),
                   t.b("m_DebugPreparePunch")};
    prepareGrabCoolDown_ = t.f("m_PrepareGrabCoolDownTime");
    repelCoolDown_ = t.f("m_PrepareGrab_RepelCooldown");
    biteDamage_ = t.f("m_DamageFirstattack");
    m_Evolve_DoorBreakCoeff = t.f("m_Evolve_DoorBreakCoeff");  // +0x550
    prepareTurnCurve_ = curveGet(t.key("m_PrepareGrab_RotationSpeedCoeffCurve"));
    jammerPunchDamage_ = t.f("m_JammerDamageFirstattack_Punch");
    for (size_t i = 0; i < 2; i++)
        m_Melee_HitCombo_PercentLife[i] =
            std::bit_cast<f32>(values.keyElement("m_Melee_HitCombo_PercentLife", i).value_or(0));
    m_Armored = values.u32Field("m_Armored").value_or(0);
    m_Armored_ArmorFactor = values.f32Field("m_Armored_ArmorFactor").value_or(0.0f);
    m_Armored_HeadShotDamage = values.f32Field("m_Armored_HeadShotDamage").value_or(0.0f);
    m_Armored_HeadShotDamageMaxBeforeRemoveHelmet =
        values.f32Field("m_Armored_HeadShotDamageMaxBeforeRemoveHelmet").value_or(0.0f);
    m_RadarJammer_Enabled = t.b("m_RadarJammer_Enabled");
    specialsRead(values);  // the special types' fields (BunnyActorSpecials.cpp)

    // m_ScriptPhases (+0x5C4, 0xB0-byte entries, registration 0x1009E1B0): the data's own list, which
    // the reflection fills at the object's creation. Zombie_Actor.reflx has one entry (no
    // destination, stance 0, speed 1.5, no wait animation, checked at the destination, cut on a
    // hit); the spawner's take replaces the list (tuningTake), so only a zombie that takes no
    // tuning keeps it: the infected former survivor's (PlayerZombieSpawner mode 3)
    for (size_t i = 0, n = values.arraySize("m_ScriptPhases"); i < n; i++) {
        const reflx::View entry = values.element("m_ScriptPhases", i);
        ScriptPhase ph;
        if (const u32 key = entry.keyField("m_Move_DestObj").value_or(0))
            if (OBJ* dest = g_ai_EngineInterface->levelObjectGet(key))
                ph.destination = g_AIFunctionTable->OBJ_ObjRefGet(dest);
        ph.stance = entry.i32Field("m_stance").value_or(-1);
        ph.speed = entry.f32Field("m_Move_Speed").value_or(0.0f);
        for (size_t a = 0, an = entry.arraySize("m_Wait_Anim"); a < an; a++)
            if (auto anim = entry.keyElement("m_Wait_Anim", a)) ph.waitAnims.push_back(i32(*anim));
        ph.checkAtDestination = entry.boolField("m_Trigger_CheckAtDestination").value_or(false);
        ph.trigger = ai::Trigger(entry.structField("m_Trigger_ToCheck"));
        ph.cutAnimOnHit = entry.boolField("m_Phase_CutAnimOnHit").value_or(false);
        ph.ragdoll = entry.boolField("m_Ragdoll").value_or(false);
        m_ScriptPhases.push_back(std::move(ph));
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
    const BaseEnemy_Puppet* p = body();  // vt+0xA4

    return p ? p->ragdollFull() : true;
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
    if (EnemyManager* m = EnemyManager::instance()) m->unregisterEnemy(object);  // the AI manager's +0x54
    sonar_.unregister();  // 0x101F12C0
    gamerTagRemove();  // a former survivor's name tag, 0x1012FBC0
    puppetRelease();  // 0x1025C270
}

void BunnyActor::init() {
    // 0x102562C0: the Entity's init (0x1025CAA0), vt+0x104 (0x10097960: the table DAT_10366930,
    // 0x1025DE10(0xBF)), +0x2B0..+0x2B8 = −1
    Entity::init();
    behavioursInit(bunnyBehaviourTable(), 0xBF);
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
    if (EnemyManager* m = EnemyManager::instance()) {
        m->registerEnemy(object, type(), false);  // (+0xE7A: a player's zombie, never here)
        registered_ = true;
    }

    // Its sonar entry registered on its object (0x10006150, 0x101F10D0)
    sonar_.registerAs(object);

    // vt+0x208 (0x10095C00): behaviour 0x24 from the table (0x10092EF0), its action 0x4C when +0x2EC
    // is 1 else none, no delay (0x10091DE0); started directly (0x10253F60), the handle let go.
    // +0x2EC (vt+0xD8's setter 0x10255A10) stays 0, the constructor's: its only caller is the
    // RTS mode's AI_Spawner_Multiple (0x10239E30), which no campaign level copies.
    {
        auto b = std::make_unique<BehaviourDelayedAction>();
        b->configure(-1, 0.0f);
        BehaviourHandle h;
        startDirect(h, std::move(b));
    }

    // A zombie that doesn't roam drops the interest points from its capacity, unless an
    // omniscience was set (+0x3CD)
    if (roamingRadius_ <= 1e-07f && !omniscientCalled_) capacitySet(capacity_ & ~0x1000u, true);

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
    if ((!playerZombie_ && itemPolicy_ == 0) || itemPolicy_ == 2)
        if (ItemsDropManager* m = ItemsDropManager::instance()) m->zombieRegister(object);

    // The virucide: rolled with no policy (+0xEE4 0, 0x10097840), else not to be rolled (+0xEE0)
    if (m_VirucidePolicy == 0) {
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
    const BunnyPuppet* bp = dynamic_cast<const BunnyPuppet*>(body());
    const i32 pushedId = bp ? bp->pushedId() : -1;
    if (puppet_) {
        if (speedCategory_ == 0) speedCategory_ = i32(g_zd_Random.step() % 3u + 1u);

        // The sleeper: the puppet in category 6 or 2 (0x102720B0)
        sleeperSet(puppet_->category(6) || puppet_->category(2));  // 0x10098940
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
    const i32 c = speedCategory_ - 1 < 0 ? 0 : speedCategory_ - 1;
    const f32 n = rageSettings_[c].missedGrabsToEnrage;
    if (0.0f < n) rage_ = 1.0f / n + rage_;
}

void BunnyActor::deathStart() {
    // 0x10095D50
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (InterestManager* im = InterestManager::instance()) im->removeFor(ai.OBJ_ObjRefGet(object));

    // The puppet's rain attachments let go (0x10266250: the three linked objects destroyed), for every
    // zombie with a puppet (vt+0xA4): a zombie killed in the rain doesn't keep them until the decay
    if (BaseEnemy_Puppet* p = body()) p->effects().rainFxClear();

    // The super zombie's look off (0x1026AA80)
    if (superZombie_)
        if (BaseEnemy_Puppet* p = body()) p->effects().superLookStop();

    // The spitter's smoke let go (0x1026A250)
    if (spitter_)
        if (BaseEnemy_Puppet* p = body()) p->effects().spitterSmokeStop();

    // A screamer's or a screamer's spawn's aura and burst let go (0x10269D90, 0x10269D20)
    if (screamer_ || screamerSpawned_)
        if (BaseEnemy_Puppet* p = body()) {
            p->effects().screamerAuraStop();
            p->effects().screamBurstStop();
        }
    if (playerZombie_ && !deadStance_ && !reviving()) playerZombieKilled();  // 0x10095D50
    ai.OBJ_ControlSet(object, 0, 0x40000);
    if (puppet_) ai.OBJ_ControlSet(puppet_->object, 0, 0x40000);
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
    const PlayerManager* pm = PlayerManager::instance();

    return !(pm && pm->cinematicLocksNPCs());
}

void BunnyActor::update3(f32 dt) {
    // 0x10094640 -> 0x102531D0 -> 0x1025B300
#pragma clang fp contract(off)
    commandResolve();

    // 0x1009AFF0: its sonar entry, registered (+0xED0), at its object's place (+0xEC0) and detectable
    // (+0xEBC) while alive with a puppet (+0xBC's vt+0x94(0)) not in category 6 (0x102720B0)
    if (sonar_.registered) {
        sonar_.position = object->posGet();
        sonar_.detectable = 0.0f < health() && puppet_ && !puppet_->category(6);
    }

    // With the first valid player (0x102DB610: a slot with a state of 0 and an actor) whose game
    // player (+0x328) is set, the distance between their objects (3D): the explosive's gas leak
    // (BunnyActorSpecials.cpp), then the jammer's torch part, every other zombie's clearing it
    // (BunnyActorSpecials.cpp)
    PlayableActor* pa = nullptr;
    if (PlayerManager* pm = PlayerManager::instance())
        for (int i = 0; i < 4 && !pa; i++)
            if (Player* p = pm->slot(i); p && p->state == 0 && p->actor) pa = p->actor;
    if (!pa || !pa->player()) return;
    const Gear::Vec3 a = object->posGet(), b = pa->object->posGet();
    const f32 dy = a.y - b.y;
    const f32 d = std::sqrt((a.x - b.x) * (a.x - b.x) + dy * dy + (a.z - b.z) * (a.z - b.z));

    gasLeakUpdate(d);
    jammerTorchUpdate(*pa, d, dt);

    // The former survivor's name tag (BunnyActorDamage.cpp)
    gamerTagUpdate(*pa, dt);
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
        if (m_DetectorType != 2) {
            m_DetectorType = savedType_;  // 0x10258A40
            capacitySet(savedCapacity_, true);  // 0x10258BC0
        }

        life = savedLifeTime_;
        m_detectionDistance = savedDistance_;
    } else {
        m_DetectorType = 0;
        m_detectionDistance = m_sleeperDetectionDistance;
        if (capacity_ != 0) capacitySet(0x110, true);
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
    const i32 i = speedCategory_ - 1 > 0 ? speedCategory_ - 1 : 0;
    inRageRadius_ = distance < rageSettings_[i].radius;
}

void BunnyActor::rageUpdate(f32 dt) {
    // 0x10098430
#pragma clang fp contract(off)
    const bool run = puppet_->category(0x1B);
    if (speedCategory_ == 1) {
        rage_ = 0.0f;
    } else if (speedCategory_ == 3) {
        rage_ = 1.0f;
    } else if (rage_ < 1.0f) {
        const i32 i = speedCategory_ - 1 > 0 ? speedCategory_ - 1 : 0;
        const Rage& r = rageSettings_[i];
        if (inRageRadius_ && 0.0f < r.timeToEnrage)
            rage_ = dt / r.timeToEnrage + rage_;
        else if (!inRageRadius_ && 0.0f < r.timeToCoolDown)
            rage_ = rage_ - dt / r.timeToCoolDown;
        if (run) rage_ = 1.0f;
        f32 v = rage_;
        if (rage_ < 0.0f) v = 0.0f;
        if (1.0f - rage_ < 0.0f) v = 1.0f;
        rage_ = v;
    }

    // At full rage and not running yet, from category 0: the run's category (0x1B), kept as the
    // puppet's forced one (+0xACC)
    if (rage_ == 1.0f && !run && puppet_->category(0)) {
        puppet_->categorySet(0x1B);
        if (auto* b = dynamic_cast<BunnyPuppet*>(puppet_)) b->forcedCategorySet(puppet_->categoryCurrent());
    }
}

bool BunnyActor::attacking() const {
    // 0x10097A00 (m_WhichController is 0: the default controller)
    return controller_ && controller_->grabberHeld();
}

bool BunnyActor::runningRage() const {
    // 0x100983C0
    if (1.0f <= rage_) return true;
    return puppet_ && puppet_->category(0x1B);
}

i32 BunnyActor::turnGeneric(Gear::Vec3 direction, bool alerted, f32* turn, f32* angle) const {
    // 0x100972A0
    const Puppet* p = puppet_;
    if (!p) return -1;
    const i32 base = alerted ? 0x5000002 : 0x6000001;
    *turn = 0.0f;
    *angle = 0.0f;
    const Gear::Vec3 up = object->bankingGet();  // vt+0x34
    const Gear::Vec3 sight = object->sightGet();  // vt+0x2C
    const f32 a = vecAngle(direction, sight, up);  // 0x10300540

    *angle = a;
    i32 g = base;
    if (1.0471976f < std::fabs(a)) {
        const bool positive = 0.0f <= a;
        i32 add;
        if (std::fabs(a) <= 2.6179938f) {
            add = positive ? 3 : 1;
            *turn = positive ? 1.5707964f : -1.5707964f;
        } else {
            add = positive ? 4 : 2;
            *turn = positive ? 3.1415927f : -3.1415927f;
        }

        g = base + add;
        if (p->genericLookup(g) == -1) {  // 0x10273020
            *turn = 0.0f;
            g = base;
        }
    }

    if (alerted && p->genericLookup(g) == -1) g = 0x5000000;
    if (p->genericLookup(g) == -1) g = -1;
    return g;
}

bool BunnyActor::forcePunch(bool lethal) const {
    // 0x100B2D30: a grab needs the first attack done (or Survivor without
    // m_ForceFirstPunch_Survivor), a jammer's punch lethal, an
    // explosive's m_Explosif_CanGrab and a helmeted armored zombie's m_Armored_CanGrab
    // (docs/gameplay/zombie_types.md 4.5, 6.1)
    const bool survivorNoForce = profileSurvivor() && !m_ForceFirstPunch_Survivor;  // 0x101BD280, +0xBFC
    const bool grabAllowed = (survivorNoForce || !firstAttackPunch_) && (!m_RadarJammer_Enabled || lethal) &&
                             (!explosive_ || m_Explosif_CanGrab) && (!(m_Armored & 1) || m_Armored_CanGrab);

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
    const f32 r = g_zd_RandomTable.next() * roamingRadius_;
    const f32 a = g_zd_RandomTable.next() * 6.2831855f - 3.1415927f;
    const Gear::Vec3 p{std::cos(a) * r + roamingCenter_.x, std::sin(a) * r + roamingCenter_.y, roamingCenter_.z};
    navigation::Path* path = g_navigation_Interface ? g_navigation_Interface->pathNew() : nullptr;

    if (!path) {
        roamValid_ = false;
        return;
    }

    navigation::PathRequest req;  // 0x10093AF0 (radius 5, partial)
    req.start = object->posGet();
    req.dest = p;
    req.layer = pathFindLayer();  // +0x220
    req.areaMask = pathAreaMask();  // vt+0xF4
    req.linkTypeLow = pathLinkTypes() | 1u;  // vt+0xF0 | 1
    if (path->compute(&req) == 0) {
        // An interest point near it (InterestManager 0x10295C80, the one the last roam took given
        // back first, 0x10295B60, and not picked again)
        Gear::Vec3 listed;
        InterestManager* interest = InterestManager::instance();  // (DAT_1038D7B4 + 0x50, not tested)
        InterestPoint* point = interest ? interest->pointNearest(p, &listed, interestPoint_) : nullptr;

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
            roamPointSet(p);
        }
    } else {
        roamValid_ = false;
    }

    path->release();
}

Gear::Vec3 BunnyActor::eye() const {
    // vt+0x5C (0x100534E0): the puppet's vt+0xF0 (0x1008D630, the head's cached position)
    if (const BaseEnemy_Puppet* p = body()) return p->headPosition();
    return object->posGet();
}

f32 BunnyActor::maxSpeed() const {
    // vt+0x64 (0x10097490 -> the puppet's vt+0xA4)
    BaseEnemy_Puppet* p = body();
    return p ? p->maxSpeed() : 0.0f;
}

u32 BunnyActor::pathLinkTypes() const {
    // 0x10097450
    const u32 types = Actor::pathLinkTypes();  // 0x10255110
    if (const BaseEnemy_Puppet* p = body(); p && p->effects().legCut()) return 9;
    return types;
}

bool BunnyActor::blocked(bool walls, bool actors, bool strict) const {
    // vt+0x17C (0x100974B0 -> the puppet's 0x100CF140)
    const BaseEnemy_Puppet* p = body();
    return p && p->blocked(walls, actors, strict);
}

void BunnyActor::tuningTake(const ZombiTunning& t) {
    // 0x100994A0 (0x10094350 copies the tuning to +0xD30)
    tuning_ = t;
    speedCategory_ = t.speedCategory;  // +0x46C
    if (0.0f < t.sleeperWakeDistance)
        m_sleeperDetectionDistance = t.sleeperWakeDistance - m_sleeperImmediateDetectionDistance < 0.0f
                                         ? m_sleeperImmediateDetectionDistance
                                         : t.sleeperWakeDistance;
    roamingRadius_ = t.roamingRadius;  // +0xC10
    armouredTake(t);  // the tank's and the armored zombie's blocks (BunnyActorSpecials.cpp)
    savedCapacity_ = t.perceptionCapacity;  // +0x3D8
    capacitySet(t.perceptionCapacity, true);  // 0x10258BC0
    omniscientSet(t.omniscient, -1.0f);  // vt+0x150
    if (t.ignoreSecto) {
        g_AIFunctionTable->OBJ_ControlSet(object, 0x40000, 0);
        if (puppet_) g_AIFunctionTable->OBJ_ControlSet(puppet_->object, 0x40000, 0);
    }

    m_KeepCadaver = t.keepCadaver;  // +0x234

    // The radar jammer, explosive, spitter, evolved, super, (stuck), screamer zombies' and the
    // doctor's blocks (BunnyActorSpecials.cpp; docs/gameplay/zombie_types.md)
    specialsTake(t);

    // The scripted phases (m_ScriptPhases, +0x5C4): with m_ScriptedPhase 0 and a stance, one phase
    // {Stance, [Animation], m_Ragdoll}; else convert every 0xA0-byte spawner entry to
    // a 0xB0-byte actor entry, with speed 2.0 and the single wait animation in its list.
    // (0x100994A0: the list is emptied only where it's rebuilt: with m_ScriptedPhase 0 and a stance
    // other than -1, or with m_ScriptedPhase 1; a stance of −1 leaves the data's own list, which
    // no spawner of the data has: its stances are 0 and up)
    if (t.scriptedPhase == 0) {
        if (t.stance != -1) {
            m_ScriptPhases.clear();
            ScriptPhase ph;
            ph.stance = t.stance;
            if (t.animation != -1) ph.waitAnims.push_back(t.animation);
            ph.ragdoll = t.ragdoll;
            m_ScriptPhases.push_back(ph);
        }
    } else {
        m_ScriptPhases.clear();
        for (const auto& source : t.scriptedPhases) {
            ScriptPhase ph;
            if (source.destination)
                if (OBJ* dest = g_ai_EngineInterface->levelObjectGet(source.destination))
                    ph.destination = g_AIFunctionTable->OBJ_ObjRefGet(dest);
            ph.stance = source.stance;
            ph.speed = 2.0f;  // 0x100994A0: local_b8 = 0x40000000
            ph.waitAnims.push_back(source.animation);
            ph.checkAtDestination = source.checkAtDestination;
            ph.trigger = source.trigger;
            ph.cutAnimOnHit = source.cutAnimOnHit;
            ph.ragdoll = source.ragdoll;
            m_ScriptPhases.push_back(std::move(ph));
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
    if (OBJ* rope = t.constraint ? g_ai_EngineInterface->levelObjectGet(t.constraint) : nullptr) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (MDF* rm = ai.OBJ_MDFGet(rope, 0x44, 0); rm && puppet_) {
            physics::Interface& phys = *g_physics_Interface;
            physics::Body* top = phys.entityGet(rm)->bodyGet(0);
            physics::Entity* ragdoll = phys.entityGet(ai.OBJ_MDFGet(puppet_->object, 0x44, 1));
            physics::Body* head = ragdoll->bodyGet(6);
            const u32 n = ragdoll->bodyCountGet();

            for (u32 i = 0; i < n; i++) {
                physics::Body* b = ragdoll->bodyGet(i);
                b->sleepingAngularVelocitySet(0.3f);  // vt+0xC8
                b->sleepingLinearVelocitySet(0.3f);  // vt+0xC0
                b->sleepingStillDurationSet(0.4f);  // vt+0xD0
            }

            const Gear::Vec3 onTop{0.0f, 0.0f, 0.0f}, onHead{t.constraintLength, 0.0f, 0.0f};
            if (rope_) {
                phys.jointRelease(rope_);
                rope_ = nullptr;
            }

            rope_ = phys.pointToPointCreate("Hung zombie rope constraint", top, head, &onTop, &onHead);
            if (loot_) loot_->hangedBodySet();  // +0xE5C's +0x68 / +0x2D8, vt+0xFC (0x1000027 / 0x1000028)
            m_Constraint = rope;
            if (auto* bp = dynamic_cast<BunnyPuppet*>(body())) bp->ropeSet(rope);  // vt+0xA4
            ropeSkeleton_ = ai.OBJ_MDFGet(rope, 6, 0);
            if (ropeSkeleton_) {
                const Gear::Vec3 at = rope->posGet();  // vt+0x18
                ai.SKL_GlobalTranslationSet(ropeSkeleton_, i64(0xF00211B5u), &at);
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
    m_VirucidePolicy = t.virucidePolicy;
    if (m_VirucidePolicy == 1) {
        virucide_ = true;
        scannerLog(8, object, 1);  // (tools)
    } else if (m_VirucidePolicy == 2)
        virucide_ = false;
    if (screamerSpawned_)
        if (BaseEnemy_Puppet* p = body()) {
            p->effects().screamerAuraStart();
            screamerVfxIn_ = m_SpawnedFromScreamer_TimeWithVFX;
        }
    if (loot_ && (1e-07f < std::fabs(t.offset.x) || 1e-07f < std::fabs(t.offset.y) || 1e-07f < std::fabs(t.offset.z)))
        loot_->pointOffsetSet(t.offset);  // 0x100986E0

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

    for (u32 i = 0; manager && i < 4; i++) {
        const Player* slot = manager->player(i);
        if (slot && slot->state == 0 && slot->actor) {
            first = slot->actor;
            break;
        }
    }

    if (first && stimulus == 0) {
        const f32 range = first->smellDistance() + (playing ? m_SmellDistanceOffset : 0.0f);
        const Gear::Vec3 at = object->posGet();
        for (u32 i = 0; i < 4; i++) {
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
// Its brain is the controller's state 9 (bunny_controller_stuck.cpp), its maps the puppet's
// (bunny_puppet_stuck.cpp).
void BunnyActor::stuckSet(bool on, i32 type) {
    // 0x10099340: +0xE78 and +0xE74 set for every zombie; a stuck one walks (speed category 1,
    // +0x46C) without rage (+0xE40), and its body (vt+0xA4) has no ragdoll (+0x44) and its type's
    // map (another type: none)
    stuck_ = on;
    stuckType_ = type;
    if (!on) return;
    speedCategory_ = 1;
    rage_ = 0.0f;
    BaseEnemy_Puppet* p = body();
    if (!p) return;
    p->ragdollAuthorizeSet(false);  // +0x44 m_bAuthorizeRagdoll
    auto* bp = dynamic_cast<BunnyPuppet*>(p);
    if (!bp) return;
    if (type == 1)
        bp->stuckMap1Set();  // 0x10086AE0
    else if (type == 2)
        bp->stuckMap2Set();  // 0x10086F50
    else if (type == 3)
        bp->stuckMap3Set();  // 0x10087060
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
    if (EnemyManager* m = EnemyManager::instance()) m->unregisterEnemy(object);  // the AI manager's +0x54
    sonar_.unregister();  // 0x101F12C0
    if (EntityManager* m = EntityManager::instance()) m->destroyAdd(this);  // 0x102A7010
}

bool BunnyActor::decayAllowed() const {
    // 0x10095C40: Actor's released flag and no active finish/loot/serum interaction.
    return Actor::decayAllowed() && (!m_finishHimCallback || !m_finishHimCallback->inUse()) &&
           !m_takeSerumCallback->inUse() && (!loot_ || !loot_->enterCallback().inUse());
}

void BunnyActor::decayStart() {
    // 0x10095F60: mark +0xE8B, then the enemy puppet's CharacterVFX.
    decaying_ = true;
    if (auto* p = body()) p->effects().decayStart();
}

// rabbids::BunnyActor's difficulty values: the numbers a zombie takes from the profile's Easy
// ("Chicken") or Survivor byte, or Normal when neither is set (docs/gameplay/zombies.md 2.4, 4.4).
// Each is one small function of the DLL that tests 0x101BD080 (Easy, SM+0xAFD) and, when it is clear,
// 0x101BD280 (Survivor, SM+0xAFE); Rabbids/Save/SaveManager/profile_difficulty.h has both readers.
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
    Puppet* p = puppet_ ? puppet_->puppetOfKind(0) : nullptr;
    if (!quiet && !m_Armored && healthOf(false) > 1 && !crossing(false) && p && !(p->customFlags() & 8) &&
        !p->category(7) && !p->category(2) && !p->category(3) && canDo(7, false)) {
        DamageInfo flinch;
        flinch.target = g_AIFunctionTable->OBJ_MdfByRankGet(object, 0);
        flinch.type = 0x101;
        flinch.damage = 1;
        flinch.dir = paf.dir;
        flinch.pos = paf.pos;
        flinch.sender = paf.sender;
        flinch.weaponType = 1;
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
namespace {
constexpr i64 kZde = 0x13, kSoftColZone = 11;
constexpr i64 kMaxZones = 0x10;
}  // namespace

void BunnyActor::pushNeighbours(i32 id) {
    // 0x100953D0: the puppet's soft collision zone (vt+0xA4 -> vt+0xE0 -> +4)
    BaseEnemy_Puppet* p = body();
    MDF* zone = p ? p->softColGet()->zone() : nullptr;
    if (!zone) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const Gear::Vec3 v = velocity();  // vt+0x70: the puppet's velocity (vt+0xB0)
    const Gear::Vec3 at = p->object->posGet();

    // The zones of class 0x13 and ID 11 (the other bodies' soft collision zones) the zone overlaps
    ai.SCR_AddFilter(0x10001, kZde, 0, 0, 0);
    ai.SCR_AddFilter(0x90001, kSoftColZone, 0, 0, 0);
    MDF* zones[kMaxZones];
    const i64 n = ai.ZDE_OverlapSnPBvBvGetAllMdf(zone, zones, kMaxZones);
    for (i64 i = 0; i < n; i++) {
        // A zombie's (custom bit 4) living body's (not bit 8, the death's) zone, its object not
        // pushed yet in this window
        const u32 bits = u32(ai.ZDE_CustomBitsGet(zones[i]));
        OBJ* other = ai.MDF_OwnerGet(zones[i]);
        if ((bits & 8) != 0 || (bits & 4) == 0 || !other) continue;
        bool done = false;
        for (OBJRef* r : pushed_)
            if (ai.SCR_ObjRefResolve(r) == other) {
                done = true;
                break;
            }
        if (done) continue;

        // The direction to it; front when the velocity along it is above 0.9 (m/s)
        const Gear::Vec3 o = other->posGet();
        const f32 dx = o.x - at.x, dy = o.y - at.y, dz = o.z - at.z;
        const f32 inv = 1.0f / std::sqrt((dy * dy + dx * dx) + dz * dz);
        const Gear::Vec3 dir{inv * dx, inv * dy, inv * dz};
        const bool front = 0.9f < (v.y * dir.y + v.x * dir.x) + v.z * dir.z;

        pushed_.push_back(ai.OBJ_ObjRefGet(other));  // (0x10006150)

        // 0x10010780: to its rank-0 modifier, 0x8002 in the id-1 part going at it, else 0x8004;
        // damage 1, no impulse, from this zombie, at its body's position, weapon type 9, one empty
        // record (0x1001D380(0))
        const u32 type = (id == 1 && front) ? 0x8002 : 0x8004;
        pafMessageSend(ai.OBJ_MdfByRankGet(other, 0), type, dir, 1.0f, 0.0f, this, at, 9, 0, 0, DamageInfoBodyPart{},
                       nullptr);
    }
}

}  // namespace Rabbids
