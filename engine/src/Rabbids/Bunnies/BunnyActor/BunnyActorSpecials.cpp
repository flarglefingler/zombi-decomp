#include <cmath>

#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Bunnies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Weapons/Projectiles/Effect_Base.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Bunnies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Bunnies/BunnyController/BunnyController.h"
#include "Rabbids/Puppet/Puppet.h"

// rabbids::BunnyActor's special zombies: the tuning's reading and the take's blocks (0x100994A0) for the armored,
// radar jammer, explosive, spitter, evolved, super and screamer zombies and the doctor, the link types their paths
// may take (0x100975C0), and each special's own run-time part: the explosive's zone, trigger, explosion and gas leak
// (0x10096150, 0x10097F20, 0x10094640), the jammer's damage, teleport points, draws and torch (0x10097500,
// 0x100B2540, 0x100A5E40, 0x100A5F00, 0x10098320), the screamer's clock, spawners and copies (0x100B29B0,
// 0x100B68F0, 0x100AD8C0, 0x100AD830, 0x10094AC0) and the spitter's range, test and clock (0x10098FF0, 0x10098DB0,
// 0x100B8A30).
// Was: bunny_actor_specials.cpp, bunny_actor_explosive.cpp, bunny_actor_jammer.cpp, bunny_actor_screamer.cpp,
// bunny_actor_spitter.cpp (wave 4.2)
// Spec: docs/gameplay/zombie_types.md (4 armored, 5 spitter, 6 explosive, 8 radar jammer, 9 screamer).

namespace Rabbids {

namespace {
// The take's body categories (BaseEnemy_Puppet's vt+0x120, BunnyPuppet's forced category +0xACC) of each special
constexpr i32 kCategoryArmoured = 10;  // walk style A (0x100994A0's armored block)
constexpr i32 kCategorySpitter = 0xC;
constexpr i32 kCategoryExplosive = 0x19;
constexpr i32 kCategoryScreamer = 0x1A;
constexpr i32 kCategoryJammer = 0x1B;

// The body categories that the spit's and the scream's tests read (0x102720B0): crawling, eating, lying, on a ladder
constexpr i32 kCategoryCrawling = 4;
constexpr i32 kCategoryEating = 7;
constexpr i32 kCategoryLying = 2;
constexpr i32 kCategoryLadder = 3;

// The speed categories the take sets (+0x46C)
constexpr i32 kSpeedCategoryWalking = 1;  // walking, no rage
constexpr i32 kSpeedCategoryRunning = 3;  // the jammer, the evolved and the super zombie: full rage

// The armored zombie's m_Armored bits (+0x4F8) and its shape-manager part
constexpr u32 kArmoredHelmetBit = 1u;  // with m_Armored_WithHelmet
constexpr u32 kArmoredBodyBits = 0xE;  // the spine, the forearms and the legs
constexpr u32 kBodyPartHelmet = 0x40;  // the Shape_Manager's body part 0x40 (0x100717C0 -> 0x1027B7F0)

// The custom bit the impact manager skips (rabbids::SFXManager 0x1028E1F0: no material impact)
constexpr i64 kCustomBitNoMaterialImpact = 0x40000000;

// The jammer's combo thresholds are scaled by this (+0x1D4..+0x1DC), and the flicker picks one of this many curves
constexpr f32 kJammerComboThresholdScale = 3.0f;
constexpr i32 kJammerFlickCurveCount = 3;  // 0x100962C0: one of the three curves by the generator

// The area mask of the link types (+0x294) and the two link types (0x10, 0x20: the ladders, actions 0x1EA and 0x1EB)
// an evolved or super zombie adds to the base list (0x100975C0; docs/gameplay/zombie_types.md 2.4)
constexpr u8 kAreaMaskAll = 0xFF;
constexpr u32 kLinkTypeLadder10 = 0x10;
constexpr u32 kLinkTypeLadder20 = 0x20;

// The explosive's paf (0x10097F20): the bones that do not count as a body hit, the paf types and the weapon types
constexpr u32 kSpine = 0x530EC1CB;
constexpr u32 kHead = 0x07C159A2;
constexpr u32 kNeck = 0x8023796D;
constexpr u32 kLeftForeArm = 0x89B93A80;
constexpr u32 kRightForeArm = 0x7257A1AA;
constexpr u32 kLeftLeg = 0x060DF401;
constexpr u32 kRightLeg = 0x863D09FC;
constexpr u32 kPafTypePush = 0x8000;      // a push (the boots' kick)
constexpr u32 kPafTypeKick = 0x8020;      // a kick
constexpr u32 kPafTypeKilled = 0x80000;   // killed outright, taken away (the dispatch 0x10255510 kills the zombie)
constexpr u32 kPafExplosionBit = 12;      // bit 12 (0x1000): an explosion
constexpr u32 kPafBurnBit = 9;            // bit 9 (0x200): fire
constexpr i32 kWeaponTypeBat = 6;         // the bat
constexpr i32 kWeaponTypeBoots = 9;       // the boots' push
constexpr i32 kWeaponTypeMelee15 = 0x15;  // [I] a melee weapon besides the bat (the nailed bat or the shovel)
constexpr i32 kWeaponTypeMelee16 = 0x16;  // [I] the same
}  // namespace

// rabbids::BunnyActor's special types: what the spawner's tuning makes of a zombie (0x100994A0's
// blocks: the armored, radar jammer, explosive, spitter, evolved, super and screamer zombies and
// the doctor) and the link types its paths may take (0x100975C0). Each type's behaviours are in
// their own files. docs/gameplay/zombie_types.md.
void BunnyActor::specialsRead(const reflx::View& values) {
    // The fields of the registration 0x1009BF30 the take reads
    Tuning tuning(values, kClassName);
    m_JammerFlashLight_OffsetPos = tuning.readVec3("m_JammerFlashLight_OffsetPos");
    m_JammerFlashLight_OffsetRotations = tuning.readVec3("m_JammerFlashLight_OffsetRotations");
    m_JammerHealth = {tuning.readFloat("m_JammerHealth"), tuning.readFloat("m_Jammer_HeadShot"),
                      tuning.readFloat("m_JammerDamageFirstattack_Punch")};
    m_Explosif_ = {tuning.readFloat("m_Explosif_Health"), tuning.readFloat("m_Explosif_HeadShot"),
                   tuning.readFloat("m_Explosif_DamageFirstattack_Punch")};
    m_Armored_ = {tuning.readFloat("m_Armored_Health"), tuning.readFloat("m_Armored_HeadShot"),
                  tuning.readFloat("m_Armored_DamageFirstattack_Punch")};

    m_Spitter_ = {tuning.readFloat("m_Spitter_Health"), tuning.readFloat("m_Spitter_HeadShot"),
                  tuning.readFloat("m_Spitter_DamageFirstattack_Punch")};
    m_Evolve_ = {tuning.readFloat("m_Evolve_Health"), tuning.readFloat("m_Evolve_HeadShot"),
                 tuning.readFloat("m_Evolve_DamageFirstattack_Punch")};
    m_SuperZombie_ = {tuning.readFloat("m_SuperZombie_Health"), tuning.readFloat("m_SuperZombie_HeadShot"),
                      tuning.readFloat("m_SuperZombie_DamageFirstattack_Punch")};
    m_Screamer_ = {tuning.readFloat("m_Screamer_Health"), tuning.readFloat("m_Screamer_HeadShot"),
                   tuning.readFloat("m_Screamer_DamageFirstattack_Punch")};
    m_Armored_BurnDuration = tuning.readFloat("m_Armored_BurnDuration");
    m_Armored_CanGrab = tuning.readBool("m_Armored_CanGrab");    // +0x4EC
    m_Explosif_CanGrab = tuning.readBool("m_Explosif_CanGrab");  // +0x4D6
    m_Explosif_EffectZoneObj = tuning.readKey("m_Explosif_EffectZoneObj");                // +0x4CC
    m_Explosif_ExplodeOnMembersShoot = tuning.readBool("m_Explosif_ExplodeOnMembersShoot");  // +0x4D4
    m_Explosif_ExplodeOnPush = tuning.readBool("m_Explosif_ExplodeOnPush");                  // +0x4D5
    m_Explosif_DistanceToStopSound = tuning.readFloat("m_Explosif_DistanceToStopSound");      // +0x4E4

    m_JammerTimeBeforeReappearing[0] = tuning.readFloat("m_JammerTimeBeforeReappearing");
    m_JammerTimeBeforeReappearing[1] = tuning.readFloat("m_JammerTimeBeforeReappearingMaxRand");
    m_JammerTimeBeforeReAttaquing[0] = tuning.readFloat("m_JammerTimeBeforeReAttaquing");
    m_JammerTimeBeforeReAttaquing[1] = tuning.readFloat("m_JammerTimeBeforeReAttaquingMaxRand");
    m_JammerTimeBetween2Flick[0] = tuning.readFloat("m_JammerTimeBetween2Flick");
    m_JammerTimeBetween2Flick[1] = tuning.readFloat("m_JammerTimeBetween2FlickMaxRand");
    m_JammerDamageBeforeTeleport = tuning.readFloat("m_JammerDamageBeforeTeleport");
    m_JammerTeleportPointsRadiusMin = tuning.readFloat("m_JammerTeleportPointsRadiusMin");
    m_JammerRadiusNotToFlick = tuning.readFloat("m_JammerRadiusNotToFlick");

    spitterSpitTime_[0] = tuning.readFloat("m_Spitter_TimeBetweenTwoSpits");
    spitterSpitTime_[1] = tuning.readFloat("m_Spitter_RandomTimeBetweenTwoSpits");
    m_Spitter_TooFarToSpitRadius = tuning.readFloat("m_Spitter_TooFarToSpitRadius");
    m_Spitter_ShootNorm = tuning.readFloat("m_Spitter_ShootNorm");
    m_Spitter_LongRangeSpitRadius = tuning.readFloat("m_Spitter_LongRangeSpitRadius");
    m_Spitter_CloseRangeAttackRadius = tuning.readFloat("m_Spitter_CloseRangeAttackRadius");
    m_Spitter_Projectile = tuning.readKey("m_Spitter_Projectile");
    m_Spitter_DamageInYourFace = tuning.readFloat("m_Spitter_DamageInYourFace");

    screamerTimer_[0] = tuning.readFloat("m_Screamer_TimerToScream");
    screamerTimer_[1] = tuning.readFloat("m_Screamer_TimerToScreamRandMax");
    m_Screamer_TimeWithVFX = tuning.readFloat("m_Screamer_TimeWithVFX");
    m_SpawnedFromScreamer_TimeWithVFX = tuning.readFloat("m_SpawnedFromScreamer_TimeWithVFX");
    m_Screamer_NoScreamRadius = tuning.readFloat("m_Screamer_NoScreamRadius");
    m_Screamer_NbZombiToSpawn = u32(tuning.readInt("m_Screamer_NbZombiToSpawn"));
    m_Screamer_AwakeSleepersRadius = tuning.readFloat("m_Screamer_AwakeSleepersRadius");
}

void BunnyActor::armouredTake(const ZombiTunning& tuning) {
    // 0x100994A0's tank and armored blocks (0x10099504..0x10099645), before the perception's.
    // The tank's weak point (+0xE94): m_WeakPoint for a tank, a random one (MTH_IntRand(0, 10): 0..9) for
    // 1; no spawner has m_Tank, so it's 0 ([I] the draw isn't mirrored: unreachable)
    weakPoint_ = tuning.tank ? tuning.weakPoint : 0;
    if (!tuning.armored) return;

    // m_Armored (+0x4F8): the helmet's bit (1) with m_Armored_WithHelmet, then the spine, forearms
    // and legs (0xE); the stats; walking (speed category 1, no rage)
    m_Armored = tuning.armoredWithHelmet ? kArmoredHelmetBit : 0u;
    if (BaseEnemy_Puppet* bodyPuppet = body()) {
        // The helmet (the Shape_Manager's body part 0x40, 0x100717C0 -> 0x1027B7F0) shown or
        // hidden; its sound parameter (0x100869C0) and the armored map (0x10086A80); walk style A
        if (Shape_Manager* shapes = instanceOf<Shape_Manager>(bodyPuppet->object))
            shapes->partsShow(kBodyPartHelmet, tuning.armoredWithHelmet);

        auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(bodyPuppet);
        if (bunnyPuppet) {
            bunnyPuppet->helmetSet(tuning.armoredWithHelmet);
            bunnyPuppet->armoredMapSet();
            bunnyPuppet->forcedCategorySet(kCategoryArmoured);  // +0xACC
        }

        bodyPuppet->categorySet(kCategoryArmoured);  // vt+0x120
    }

    m_Armored |= kArmoredBodyBits;
    maxHealth_ = m_Armored_.health;                  // +0x2C0
    m_DamageFirstattack_Punch = m_Armored_.punch;    // +0xBC8
    headshotMultiplierSet(m_Armored_.headshot);      // +0x1C0
    speedCategory_ = kSpeedCategoryWalking;          // +0x46C
    rage_ = 0.0f;                                    // +0xE40
    m_BurnDuration = m_Armored_BurnDuration;         // +0x238 = m_Armored_BurnDuration
    m_BurnDamageAmount = 0.0f;                       // +0x240

    // The custom bit the impact manager skips (rabbids::SFXManager 0x1028E1F0: no material impact)
    g_AIFunctionTable->OBJ_CustomBitsSet(object, kCustomBitNoMaterialImpact, 0);
}

void BunnyActor::specialsTake(const ZombiTunning& tuning) {
    // 0x100994A0, after m_KeepCadaver: the radar jammer's fields for every zombie (+0x480 the
    // tuning's m_JamRadius, +0x478 its m_RadarJammer_Enabled, +0x47C its m_JammerType)
    m_RadarJammer_Radius = tuning.jamRadius;
    m_RadarJammer_Enabled = tuning.radarJammer;
    m_JammerType = tuning.jammerType;

    if (m_RadarJammer_Enabled) {
        // The radar jammer: the stats, its combo thresholds ×3 (+0x1D4..+0x1DC), +0xCC4 =
        // m_Jammer_NeedBooh; her body: its map 2 (0x10086BF0), not dismemberable (+0x601, its
        // CharacterVFX's m_bCanGetDismembered), unragdolled and raging (+0x44 = 0, +0xACC = 0x1B,
        // vt+0x120), her look and hum (CharacterVFX 0x10268420(1)); the teleport points (+0xCB0);
        // speed category 3, full rage; the flicker's and the reappearance's times, three draws of
        // the table
        maxHealth_ = m_JammerHealth.health;
        headshotMultiplierSet(m_JammerHealth.headshot);
        comboThresholdsScale(kJammerComboThresholdScale);
        jammerNeedBooh_ = tuning.jammerNeedBooh;
        if (BaseEnemy_Puppet* bodyPuppet = body()) {
            auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(bodyPuppet);
            if (bunnyPuppet) bunnyPuppet->jammerMapSet();
            bodyPuppet->effects().canDismemberSet(false);
            bodyPuppet->ragdollAuthorizeSet(false);  // +0x44 m_bAuthorizeRagdoll
            if (bunnyPuppet) bunnyPuppet->forcedCategorySet(kCategoryJammer);
            bodyPuppet->categorySet(kCategoryJammer);
            bodyPuppet->effects().jammerLookSet(true, true);
        }

        jammerPoints_ = tuning.jammerTeleportPoints;

        // +0xCBC, +0xCC0..+0xCC3 and +0xD2D cleared
        jammerDamage_ = 0.0f;
        cc1_ = jammerSearched_ = jammerDeathHandled_ = false;
        lethalPunch_ = false;
        speedCategory_ = kSpeedCategoryRunning;
        rage_ = 1.0f;
        const f32 flickDraw = g_zd_RandomTable.next();
        m_JammerTimeBetween2FlickMaxRand = m_JammerTimeBetween2Flick[1] * flickDraw;  // +0xCD0
        jammerFlickClock_ = m_JammerTimeBetween2Flick[1] * flickDraw;                 // +0xCD4
        m_JammerTimeBeforeReappearingMaxRand = m_JammerTimeBeforeReappearing[1] * g_zd_RandomTable.next();  // +0xCC8
        m_JammerTimeBeforeReAttaquingMaxRand = m_JammerTimeBeforeReAttaquing[1] * g_zd_RandomTable.next();  // +0xCCC
    }

    explosive_ = tuning.explosif;  // +0xD26
    if (explosive_) {
        // The explosive: the stats, walking, not exploded (+0xD27); its zone object (a copy of
        // m_Explosif_EffectZoneObj in +0xD28) and its body's category 0x19
        maxHealth_ = m_Explosif_.health;
        m_DamageFirstattack_Punch = m_Explosif_.punch;
        exploded_ = false;
        speedCategory_ = kSpeedCategoryWalking;
        rage_ = 0.0f;
        headshotMultiplierSet(m_Explosif_.headshot);
        explosiveZoneMake();
        if (BaseEnemy_Puppet* bodyPuppet = body()) {
            if (auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(bodyPuppet))
                bunnyPuppet->forcedCategorySet(kCategoryExplosive);
            bodyPuppet->categorySet(kCategoryExplosive);
        }
    }

    spitter_ = tuning.spitter;  // +0xCD8
    if (spitter_) {
        // The spitter (0x10099A4F): the stats, always facing its target (+0x224), walking, the
        // spit's clock (+0xCDC 0) and its next time (+0xCE0, a draw of the table), +0xCE4 0; its
        // dying zone's copy (+0xCE8, OBJ_Duplicate of m_Spitter_DyingEffectZoneObj: [I] not
        // mirrored, none in the data, nor its use, 0x10095E90 / 0x10098C60); its body's category
        // 0xC, its steering's SightSpeedMaxCurve cleared (P vt+0xD4 +0x160) and CharacterVFX's
        // smoke (0x1026A210)
        maxHealth_ = m_Spitter_.health;
        m_DamageFirstattack_Punch = m_Spitter_.punch;
        headshotMultiplierSet(m_Spitter_.headshot);
        alwaysLookingAtTarget_ = true;
        speedCategory_ = kSpeedCategoryWalking;
        rage_ = 0.0f;
        spitClock_ = 0.0f;
        spitIn_ = spitterSpitTime_[1] * g_zd_RandomTable.next() + spitterSpitTime_[0];
        spitE4_ = false;
        if (BaseEnemy_Puppet* bodyPuppet = body()) {
            if (auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(bodyPuppet))
                bunnyPuppet->forcedCategorySet(kCategorySpitter);
            bodyPuppet->categorySet(kCategorySpitter);
            bodyPuppet->steeringMutable().sightSpeedCurveSet(nullptr);
            bodyPuppet->effects().spitterSmokeStart();
        }
    }

    evolvedSet(tuning.evolved);
    superZombieSet(tuning.superZombie);
    stuckSet(tuning.stuckZombie, tuning.stuckType);  // 0x10099340, the stuck zombie
    screamer_ = tuning.screamer;                     // +0xCEC

    if (screamer_) {
        // The screamer: the stats, walking, the scream's clock and its next time (a draw), his
        // copies forgotten (+0xD0C), the spawners he copies (+0xCF8) and his maximum (+0xD20);
        // his body's category 0x1A, his aura (CharacterVFX 0x10269D50) and its time
        // m_Screamer_TimeWithVFX (+0xD1C, −1: for good)
        maxHealth_ = m_Screamer_.health;
        m_DamageFirstattack_Punch = m_Screamer_.punch;
        headshotMultiplierSet(m_Screamer_.headshot);
        speedCategory_ = kSpeedCategoryWalking;
        rage_ = 0.0f;
        screamForced_ = false;
        screamClock_ = 0.0f;
        screamIn_ = screamerTimer_[1] * g_zd_RandomTable.next() + screamerTimer_[0];
        screamerCopies_.clear();
        screamerList_ = tuning.screamerList;
        screamerMax_ = tuning.screamerMax;
        if (BaseEnemy_Puppet* bodyPuppet = body()) {
            if (auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(bodyPuppet))
                bunnyPuppet->forcedCategorySet(kCategoryScreamer);
            bodyPuppet->categorySet(kCategoryScreamer);
            bodyPuppet->effects().screamerAuraStart();
            screamerVfxIn_ = m_Screamer_TimeWithVFX;
        }
    }

    // The doctor (+0xD2E) substitutes the eye's prompt, button and animation.
    doctor_ = tuning.doctor;
    if (doctor_) virucideDoctorSetup();
}

void BunnyActor::evolvedSet(bool on) {
    // 0x100960D0: +0xD25 and, when enabled, the evolved stats, speed, rage and full health.
    evolved_ = on;
    if (!on) return;
    maxHealth_ = m_Evolve_.health;
    m_DamageFirstattack_Punch = m_Evolve_.punch;
    speedCategory_ = kSpeedCategoryRunning;
    rage_ = 1.0f;
    headshotMultiplierSet(m_Evolve_.headshot);
    healthSet(healthCoefficient() * maxHealth_, false, true);  // 0x100967E0
    linkTypesSet();  // our cached 0x100975C0 result now includes the climbing links
}

void BunnyActor::superZombieSet(bool on) {
    // 0x100993E0: +0xD24, the super stats, rush map, look and full health.
    superZombie_ = on;
    if (!on) return;
    maxHealth_ = m_SuperZombie_.health;
    m_DamageFirstattack_Punch = m_SuperZombie_.punch;
    headshotMultiplierSet(m_SuperZombie_.headshot);
    speedCategory_ = kSpeedCategoryRunning;
    rage_ = 1.0f;
    if (BaseEnemy_Puppet* bodyPuppet = body()) {  // vt+0xA4
        if (auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(bodyPuppet)) bunnyPuppet->superMapSet();
        bodyPuppet->effects().superLookStart();
    }

    healthSet(healthCoefficient() * maxHealth_, false, true);  // 0x100967E0
    linkTypesSet();
}

void BunnyActor::linkTypesSet() {
    // 0x100975C0: the link types (+0x284: 1, 2, 4, 8, 0x40, 0x80, 0x200; 0x10 and 0x20 more for an
    // evolved or super zombie) and the area masks (+0x294: 0xFF)
    pathLinkTypes_ = {1, 2, 4, 8, 0x40, 0x80, 0x200};  // the link types' bits (docs/gameplay/zombie_types.md 2.4)
    pathAreaMasks_ = {kAreaMaskAll};
    if (evolved_ || superZombie_) {
        // (a prvalue: a constexpr's address would be taken by push_back's reference parameter)
        pathLinkTypes_.push_back(u32(kLinkTypeLadder10));
        pathLinkTypes_.push_back(u32(kLinkTypeLadder20));
    }
}

// rabbids::BunnyActor's explosive zombie: its zone object's copy (the take's and the start's), the
// paf receiver's trigger (0x10097F20's branch), the explosion (0x10096150) and the gas leak (vt+0x50's
// part, 0x10094640). docs/gameplay/zombie_types.md 6.
void BunnyActor::explosiveZoneMake() {
    // 0x100994A0 / 0x1009B4D0: a copy of m_Explosif_EffectZoneObj (+0x4CC, OBJ_Duplicate) into
    // +0xD28 (0x1000B810) when the template resolves and +0xD28 holds no live copy. The copy isn't
    // applied (its control flags lack 0x4) until it explodes
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model = m_Explosif_EffectZoneObj ? g_ai_EngineInterface->objectGet(m_Explosif_EffectZoneObj) : nullptr;
    if (!model) return;
    if (explosiveZone_ && ai.SCR_ObjRefResolve(explosiveZone_)) return;
    OBJ* copy = ai.OBJ_Duplicate(model);
    explosiveZone_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
}

bool BunnyActor::explosiveTrigger(DamageInfo& paf) {
    // 0x10097F20's branch (0x10098026..0x10098157): the paf's bone (Spine, or the records' most hit,
    // 0x102668E0, with a puppet and not a push); a body or limb hit (m_Explosif_ExplodeOnMembersShoot
    // +0x4D4 lets the forearms and legs count) that isn't a push (unless m_Explosif_ExplodeOnPush
    // +0x4D5), a melee weapon's hit (the bat, the nailed bat, the shovel) but a kick (0x8020), an
    // explosion (0x1000) or fire (0x200): the object the paf carries (+0x50) destroyed, the
    // explosion, and the paf turned into a kill (0x80000)
    if (!explosive_) return false;
    u32 bone = kSpine;
    if (enemyPuppet() && !(paf.type & kPafTypePush)) bone = pafBone(paf.parts);
    bool bodyHit = bone != kHead && bone != kNeck;
    if (!m_Explosif_ExplodeOnMembersShoot) {
        bodyHit = bodyHit && bone != kLeftForeArm && bone != kRightForeArm && bone != kLeftLeg && bone != kRightLeg;
    }

    if (!m_Explosif_ExplodeOnPush)
        bodyHit = bodyHit && !(paf.type & kPafTypePush) && paf.weaponType != kWeaponTypeBoots;
    const bool melee = paf.weaponType == kWeaponTypeBat || paf.weaponType == kWeaponTypeMelee15 ||
                       paf.weaponType == kWeaponTypeMelee16;
    const u32 pafType = paf.type;

    if (!(((pafType >> kPafExplosionBit) | (pafType >> kPafBurnBit)) & 1) &&
        !(pafType != kPafTypeKick && (melee || bodyHit)))
        return false;
    if (paf.f50) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (OBJ* carried = ai.SCR_ObjRefResolve(paf.f50)) ai.OBJ_DestroyRequest(carried);
    }

    explode();  // 0x10096150
    paf.type = kPafTypeKilled;
    return true;
}

void BunnyActor::explode() {
    // 0x10096150: once (not with +0xD27), with a live copy in +0xD28
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* zone = explosiveZone_ ? ai.SCR_ObjRefResolve(explosiveZone_) : nullptr;
    if (!zone || exploded_) return;

    // (the puppet's CharacterVFX's stuck projectiles destroyed, 0x102697F0: [I] its list is
    // empty, no weapon sticks here)
    const Gear::Vec3 position = object->posGet();  // vt+0x18
    zone->posSet(&position);                       // vt+0x1C

    // Its AI (OBJ_MDFGet 0x45, ai::EngineInterface vt+0x2C), an Effect_Explosion: applied (vt+0x58:
    // the offset (0, 0, 1), an empty record (0x1003B670), deleting its projectile, no owner, weapon
    // type −1, no projectile, 0, 1) and started (vt+0x7C)
    if (Effect_Base* effect = instanceOf<Effect_Base>(zone)) {
        effect->apply({0.0f, 0.0f, 1.0f}, WeaponPafRecord{}, true, nullptr, -1, nullptr, 0, true);
        effect->effectStart();
    }

    exploded_ = true;  // +0xD27
}

void BunnyActor::gasLeakUpdate(f32 playerDistance) {
    // vt+0x50's part (0x10094640): an explosive with a puppet hisses (0x10097D50) unless decaying
    // (+0xE8B, 0x10095F60), exploded or the player at m_Explosif_DistanceToStopSound
    // (+0x4E4) or beyond
    if (!explosive_) return;
    auto* bunnyPuppet = dynamic_cast<BunnyPuppet*>(body());  // vt+0xA4
    if (!bunnyPuppet) return;
    bunnyPuppet->gasLeakSet(!(decaying_ || exploded_ || m_Explosif_DistanceToStopSound <= playerDistance));
}

// rabbids::BunnyActor's radar jammer (docs/gameplay/zombie_types.md 8): the damage that sends her
// away, her teleport points and draws, the torch's flicker (and every other zombie's clearing it),
// whether the enemy manager still counts her.
void BunnyActor::healthSet(f32 value, bool head, bool notify) {
    // 0x10097500 (vt+0xE0): a jammer adds every loss that doesn't kill to +0xCBC; then the Actor's
    // (0x10255280); a loss that kills takes its sonar entry out of the players list's (0x101F12C0)
#pragma clang fp contract(off)
    if (m_RadarJammer_Enabled && value < health() && 0.0f < value) {
        jammerDamage_ = (health() - value) + jammerDamage_;
    }

    const f32 before = health();
    Actor::healthSet(value, head, notify);
    if (0.0f < before && health() <= 0.0f) sonar_.unregister();
}

bool BunnyActor::jammerTeleportDue() const {
    // 0x100B2540: alive and at least m_JammerDamageBeforeTeleport (+0x484) taken since the last
    return 0.0f < health() && m_JammerDamageBeforeTeleport <= jammerDamage_;
}

std::vector<OBJ*> BunnyActor::jammerPointObjects() const {
    // 0x100A5E40: a copy of the teleport points (+0xCB0). [I] Each the level's object of its key
    // (the tuning's references), left out when it doesn't resolve
    std::vector<OBJ*> pointObjects;
    for (u32 key : jammerPoints_) {
        if (OBJ* pointObject = g_ai_EngineInterface->levelObjectGet(key)) pointObjects.push_back(pointObject);
    }

    return pointObjects;
}

void BunnyActor::jammerDrawsAfterTeleport() {
    // 0x100A5F00: the next reappearance's and re-attack's random parts (+0xCC8, +0xCCC), two draws
    // of the table
    m_JammerTimeBeforeReappearingMaxRand = g_zd_RandomTable.next() * m_JammerTimeBeforeReappearing[1];
    m_JammerTimeBeforeReAttaquingMaxRand = g_zd_RandomTable.next() * m_JammerTimeBeforeReAttaquing[1];
}

bool BunnyActor::jammerAlive() const {
    // 0x10098320: a jammer whose death isn't handled yet (+0xCC3)
    return m_RadarJammer_Enabled && !jammerDeathHandled_;
}

void BunnyActor::jammerTorchUpdate(PlayableActor& player, f32 distance, f32 dt) {
    // vt+0x50's part (0x10094640), `distance` the distance to the player
#pragma clang fp contract(off)
    if (!m_RadarJammer_Enabled || jammerDeathHandled_) {
        // Every other zombie (and a jammer whose death is handled) clears the player's jammer
        // curve (+0xEB8 −1; its clock 0 when one was set): docs/known-bugs.md #90
        player.jammerCurveClear();
        return;
    }

    // Within her radius (0x100982E0: m_RadarJammer_Radius while her death isn't handled), the DRC manager's
    // jamming with her object and type (0x102AC2E0, called twice)
    if (distance < m_RadarJammer_Radius) {
        if (DRCManager* drc = DRCManager::instance()) {
            drc->jam(object, m_JammerType);
            drc->jam(object, m_JammerType);
        }
    }

    if (distance <= m_JammerRadiusNotToFlick) {
        player.jammerCurveClear();  // 0x10096300
    } else if (!player.jammerCurveRunning()) {  // 0x10097A20
        // Her flicker's clock (+0xCD4); past m_JammerTimeBetween2Flick plus its draw (+0xCD0): a new
        // draw (0x10013170(0, MaxRand)) and one of the three curves by the generator (0x100962C0)
        jammerFlickClock_ = jammerFlickClock_ + dt;
        if (m_JammerTimeBetween2Flick[0] + m_JammerTimeBetween2FlickMaxRand < jammerFlickClock_) {
            jammerFlickClock_ = 0.0f;
            m_JammerTimeBetween2FlickMaxRand = (m_JammerTimeBetween2Flick[1] - 0.0f) * g_zd_RandomTable.next() + 0.0f;
            player.jammerCurveStart(randomRange(0, kJammerFlickCurveCount));
        }
    } else {
        jammerFlickClock_ = 0.0f;
    }
}

// rabbids::BunnyActor's screamer (docs/gameplay/zombie_types.md 9): when he may scream, the clock
// rearmed after it, the spawners his scream copies and the copies he keeps, the auras' time, and a
// sleeper's waking.
bool BunnyActor::screamDue(f32 distance) const {
    // 0x100B29B0: alive; forced (+0xCED), or his clock (+0xCF0) past its time (+0xCF4) with the
    // target beyond m_Screamer_NoScreamRadius; his first puppet not crawling (4), his copies
    // (+0xD10) fewer than his maximum (+0xD20), not crossing a link (0x10255390(1)), and not eating,
    // lying or on a ladder (7, 2, 3)
    if (!(0.0f < health())) return false;
    if (!screamForced_ && !(screamIn_ <= screamClock_ && m_Screamer_NoScreamRadius < distance)) return false;
    const Puppet* first = puppet_ ? puppet_->puppetOfKind(0) : nullptr;  // vt+0x94(0)
    if (!first) return false;
    if (first->category(kCategoryCrawling) || !(screamerCopies_.size() < screamerMax_) || crossing(true)) return false;

    return !first->category(kCategoryEating) && !first->category(kCategoryLying) && !first->category(kCategoryLadder);
}

void BunnyActor::screamRearm() {
    // 0x100B68F0 (state 0x1E's exit): not forced, the clock 0, its time m_Screamer_TimerToScream +
    // a draw of the table × its RandMax
#pragma clang fp contract(off)
    screamForced_ = false;
    screamClock_ = 0.0f;
    screamIn_ = g_zd_RandomTable.next() * screamerTimer_[1] + screamerTimer_[0];
}

bool BunnyActor::screamerSpawners(std::vector<OBJ*>& out) const {
    // 0x100AD8C0: a copy of his list (+0xCF8); false when an entry's object is gone. [I] Each
    // the level's object of its key (the tuning's references)
    out.clear();
    for (u32 key : screamerList_) {
        OBJ* spawnerObject = g_ai_EngineInterface->levelObjectGet(key);
        if (!spawnerObject) return false;
        out.push_back(spawnerObject);
    }

    return true;
}

void BunnyActor::screamerCopyAdd(OBJ* copy) {
    // 0x100AD830: the copy's reference kept (+0xD0C)
    screamerCopies_.push_back(g_AIFunctionTable->OBJ_ObjRefGet(copy));
}

void BunnyActor::screamerUpdate(f32 dt) {
    // 0x10094AC0's end. A screamer's clock (+0xCF0) runs, and his copies whose spawner is gone, or
    // whose zombie came and doesn't live (its status not −1 and no live zombie, 0x1023CEF0), are
    // destroyed and forgotten
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (screamer_) {
        screamClock_ = screamClock_ + dt;
        for (size_t i = 0; i < screamerCopies_.size();) {
            OBJ* copy = ai.SCR_ObjRefResolve(screamerCopies_[i]);
            const AI_Spawner_Template* spawner = copy ? instanceOf<AI_Spawner_Template>(copy) : nullptr;
            if (!spawner || (spawner->status() != -1 && !spawner->liveZombie())) {
                ai.OBJ_DestroyRequest(copy);
                screamerCopies_.erase(screamerCopies_.begin() + i64(i));
            } else {
                i++;
            }
        }
    }

    // A screamer's or a screamer's zombie's aura time (+0xD1C) runs down while above −1; at 0 the
    // aura goes (CharacterVFX 0x10269D90)
    if ((screamerSpawned_ || screamer_) && -1.0f < screamerVfxIn_) {
        screamerVfxIn_ = screamerVfxIn_ - dt;
        if (screamerVfxIn_ <= 0.0f) {
            screamerVfxIn_ = -1.0f;
            if (BaseEnemy_Puppet* bodyPuppet = body()) bodyPuppet->effects().screamerAuraStop();
        }
    }
}

bool BunnyActor::sleeperWake() {
    // 0x100963E0 (its brain's part: BunnyController.cpp)
    return controller_ && controller_->sleeperWake();
}

// rabbids::BunnyActor's spitter (docs/gameplay/zombie_types.md 5): its range and its spit test
// (the brain's engage branch, bunny_controller_states.cpp) and the clock's rearm (state 0x1D).
bool BunnyActor::spitRange(f32 distance) {
    // 0x10098FF0
    if (!spitE4_) {
        if (distance < m_Spitter_CloseRangeAttackRadius) spitE4_ = true;  // +0x518
    } else if (m_Spitter_LongRangeSpitRadius <= distance) {              // +0x514
        spitE4_ = false;
    }

    return !spitE4_ && distance < m_Spitter_TooFarToSpitRadius && !crossing(true);  // +0x50C, 0x10255390(1)
}

bool BunnyActor::canSpit(Entity* target) {
    // 0x10098DB0
#pragma clang fp contract(off)
    if (!(spitIn_ <= spitClock_)) return false;  // +0xCE0, +0xCDC
    if (!target || crossing(true)) return false;

    // The puppet (vt+0x94(0)) crawling, eating, lying or on a ladder (0x102720B0)
    if (puppet_ && (puppet_->category(kCategoryCrawling) || puppet_->category(kCategoryEating) ||
                    puppet_->category(kCategoryLying) || puppet_->category(kCategoryLadder)))
        return false;
    const Gear::Vec3 targetEye = target->eye();  // vt+0x5C
    const Gear::Vec3 ownEye = eye();
    const Gear::Vec3 toTarget{targetEye.x - ownEye.x, targetEye.y - ownEye.y, targetEye.z - ownEye.z};
    const Gear::Vec3 sight = object->sightGet();  // vt+0x2C

    if (!(0.0f < sight.y * toTarget.y + sight.x * toTarget.x + sight.z * toTarget.z)) return false;

    // The ray from the own eye to the target's (0x1003C1C0: the default mask 0x52801)
    physics::Interface& physicsInterface = *g_physics_Interface;
    physics::QueryParams* query = physicsInterface.queryParamsNew();
    physics::Ray* ray = physicsInterface.rayNew();

    ray->set(&ownEye, &toTarget);  // vt+8
    if (puppet_) query->ignoreObject(puppet_->object);  // vt+0xC
    if (Puppet* targetPuppet = target->puppet(); targetPuppet && targetPuppet->object)
        query->ignoreObject(targetPuppet->object);
    ray->commit();
    query->commit();
    physics::Result* result =
        physicsInterface.castRayWorld(0, physicsInterface.worldGet(0), ray, 1, query);  // 0x1003CAA0(1, 0)
    physicsInterface.queriesRun(0);
    const bool clear = !result || result->countGet() == 0;
    if (result) physicsInterface.resultRelease(result);
    physicsInterface.queryParamsRelease(query);  // 0x1003C1F0
    physicsInterface.rayRelease(ray);

    return clear;
}

void BunnyActor::spitRearm() {
    // 0x100B8A30's tail: +0xCDC = 0, +0xCE0 = a draw × m_Spitter_RandomTimeBetweenTwoSpits +
    // m_Spitter_TimeBetweenTwoSpits
    spitClock_ = 0.0f;
    spitIn_ = spitterSpitTime_[1] * g_zd_RandomTable.next() + spitterSpitTime_[0];
}

}  // namespace Rabbids
