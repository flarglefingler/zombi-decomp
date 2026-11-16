// rabbids::BunnyActor's special types: what the spawner's tuning makes of a zombie (0x100994A0's
// blocks: the armored, radar jammer, explosive, spitter, evolved, super and screamer zombies and
// the doctor) and the link types its paths may take (0x100975C0). Each type's behaviours are in
// their own files. docs/gameplay/zombie_types.md.

#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Reflection/Tuning.h"

namespace Rabbids {

void BunnyActor::specialsRead(const reflx::View& values) {
    // The fields of the registration 0x1009BF30 the take reads
    Tuning t(values, kClassName);
    m_JammerFlashLight_OffsetPos = t.v("m_JammerFlashLight_OffsetPos");
    m_JammerFlashLight_OffsetRotations = t.v("m_JammerFlashLight_OffsetRotations");
    m_JammerHealth = {t.f("m_JammerHealth"), t.f("m_Jammer_HeadShot"), t.f("m_JammerDamageFirstattack_Punch")};
    m_Explosif_ = {t.f("m_Explosif_Health"), t.f("m_Explosif_HeadShot"), t.f("m_Explosif_DamageFirstattack_Punch")};
    m_Armored_ = {t.f("m_Armored_Health"), t.f("m_Armored_HeadShot"), t.f("m_Armored_DamageFirstattack_Punch")};
    m_Spitter_ = {t.f("m_Spitter_Health"), t.f("m_Spitter_HeadShot"), t.f("m_Spitter_DamageFirstattack_Punch")};
    m_Evolve_ = {t.f("m_Evolve_Health"), t.f("m_Evolve_HeadShot"), t.f("m_Evolve_DamageFirstattack_Punch")};
    m_SuperZombie_ = {t.f("m_SuperZombie_Health"), t.f("m_SuperZombie_HeadShot"),
                      t.f("m_SuperZombie_DamageFirstattack_Punch")};
    m_Screamer_ = {t.f("m_Screamer_Health"), t.f("m_Screamer_HeadShot"), t.f("m_Screamer_DamageFirstattack_Punch")};
    m_Armored_BurnDuration = t.f("m_Armored_BurnDuration");
    m_Armored_CanGrab = t.b("m_Armored_CanGrab");    // +0x4EC
    m_Explosif_CanGrab = t.b("m_Explosif_CanGrab");  // +0x4D6
    m_Explosif_EffectZoneObj = t.key("m_Explosif_EffectZoneObj");                  // +0x4CC
    m_Explosif_ExplodeOnMembersShoot = t.b("m_Explosif_ExplodeOnMembersShoot");      // +0x4D4
    m_Explosif_ExplodeOnPush = t.b("m_Explosif_ExplodeOnPush");                      // +0x4D5
    m_Explosif_DistanceToStopSound = t.f("m_Explosif_DistanceToStopSound");            // +0x4E4
    m_JammerTimeBeforeReappearing[0] = t.f("m_JammerTimeBeforeReappearing");
    m_JammerTimeBeforeReappearing[1] = t.f("m_JammerTimeBeforeReappearingMaxRand");

    m_JammerTimeBeforeReAttaquing[0] = t.f("m_JammerTimeBeforeReAttaquing");
    m_JammerTimeBeforeReAttaquing[1] = t.f("m_JammerTimeBeforeReAttaquingMaxRand");
    m_JammerTimeBetween2Flick[0] = t.f("m_JammerTimeBetween2Flick");
    m_JammerTimeBetween2Flick[1] = t.f("m_JammerTimeBetween2FlickMaxRand");
    m_JammerDamageBeforeTeleport = t.f("m_JammerDamageBeforeTeleport");
    m_JammerTeleportPointsRadiusMin = t.f("m_JammerTeleportPointsRadiusMin");
    m_JammerRadiusNotToFlick = t.f("m_JammerRadiusNotToFlick");
    spitterSpitTime_[0] = t.f("m_Spitter_TimeBetweenTwoSpits");
    spitterSpitTime_[1] = t.f("m_Spitter_RandomTimeBetweenTwoSpits");
    m_Spitter_TooFarToSpitRadius = t.f("m_Spitter_TooFarToSpitRadius");
    m_Spitter_ShootNorm = t.f("m_Spitter_ShootNorm");
    m_Spitter_LongRangeSpitRadius = t.f("m_Spitter_LongRangeSpitRadius");
    m_Spitter_CloseRangeAttackRadius = t.f("m_Spitter_CloseRangeAttackRadius");
    m_Spitter_Projectile = t.key("m_Spitter_Projectile");
    m_Spitter_DamageInYourFace = t.f("m_Spitter_DamageInYourFace");
    screamerTimer_[0] = t.f("m_Screamer_TimerToScream");
    screamerTimer_[1] = t.f("m_Screamer_TimerToScreamRandMax");
    m_Screamer_TimeWithVFX = t.f("m_Screamer_TimeWithVFX");
    m_SpawnedFromScreamer_TimeWithVFX = t.f("m_SpawnedFromScreamer_TimeWithVFX");
    m_Screamer_NoScreamRadius = t.f("m_Screamer_NoScreamRadius");
    m_Screamer_NbZombiToSpawn = u32(t.i("m_Screamer_NbZombiToSpawn"));
    m_Screamer_AwakeSleepersRadius = t.f("m_Screamer_AwakeSleepersRadius");
}

void BunnyActor::armouredTake(const ZombiTunning& t) {
    // 0x100994A0's tank and armored blocks (0x10099504..0x10099645), before the perception's.
    // The tank's weak point (+0xE94): m_WeakPoint for a tank, a random one (MTH_IntRand(0, 10): 0..9) for
    // 1; no spawner has m_Tank, so it's 0 ([I] the draw isn't mirrored: unreachable)
    weakPoint_ = t.tank ? t.weakPoint : 0;
    if (!t.armored) return;

    // m_Armored (+0x4F8): the helmet's bit (1) with m_Armored_WithHelmet, then the spine, forearms
    // and legs (0xE); the stats; walking (speed category 1, no rage)
    m_Armored = t.armoredWithHelmet ? 1u : 0u;
    if (BaseEnemy_Puppet* p = body()) {
        // The helmet (the Shape_Manager's body part 0x40, 0x100717C0 -> 0x1027B7F0) shown or
        // hidden; its sound parameter (0x100869C0) and the armored map (0x10086A80); walk style A
        if (Shape_Manager* shapes = instanceOf<Shape_Manager>(p->object)) shapes->partsShow(0x40, t.armoredWithHelmet);
        auto* bp = dynamic_cast<BunnyPuppet*>(p);
        if (bp) {
            bp->helmetSet(t.armoredWithHelmet);
            bp->armoredMapSet();
            bp->forcedCategorySet(10);  // +0xACC
        }

        p->categorySet(10);  // vt+0x120
    }

    m_Armored |= 0xE;
    maxHealth_ = m_Armored_.health;         // +0x2C0
    m_DamageFirstattack_Punch = m_Armored_.punch;        // +0xBC8
    headshotMultiplierSet(m_Armored_.headshot);  // +0x1C0
    speedCategory_ = 1;                        // +0x46C
    rage_ = 0.0f;                              // +0xE40
    m_BurnDuration = m_Armored_BurnDuration;      // +0x238 = m_Armored_BurnDuration
    m_BurnDamageAmount = 0.0f;                  // +0x240

    // The custom bit the impact manager skips (rabbids::SFXManager 0x1028E1F0: no material impact)
    g_AIFunctionTable->OBJ_CustomBitsSet(object, 0x40000000, 0);
}

void BunnyActor::specialsTake(const ZombiTunning& t) {
    // 0x100994A0, after m_KeepCadaver: the radar jammer's fields for every zombie (+0x480 the
    // tuning's m_JamRadius, +0x478 its m_RadarJammer_Enabled, +0x47C its m_JammerType)
    m_RadarJammer_Radius = t.jamRadius;
    m_RadarJammer_Enabled = t.radarJammer;
    m_JammerType = t.jammerType;

    if (m_RadarJammer_Enabled) {
        // The radar jammer: the stats, its combo thresholds ×3 (+0x1D4..+0x1DC), +0xCC4 =
        // m_Jammer_NeedBooh; her body: its map 2 (0x10086BF0), not dismemberable (+0x601, its
        // CharacterVFX's m_bCanGetDismembered), unragdolled and raging (+0x44 = 0, +0xACC = 0x1B,
        // vt+0x120), her look and hum (CharacterVFX 0x10268420(1)); the teleport points (+0xCB0);
        // speed category 3, full rage; the flicker's and the reappearance's times, three draws of
        // the table
        maxHealth_ = m_JammerHealth.health;
        headshotMultiplierSet(m_JammerHealth.headshot);
        comboThresholdsScale(3.0f);
        jammerNeedBooh_ = t.jammerNeedBooh;
        if (BaseEnemy_Puppet* p = body()) {
            auto* bp = dynamic_cast<BunnyPuppet*>(p);
            if (bp) bp->jammerMapSet();
            p->effects().canDismemberSet(false);
            p->ragdollAuthorizeSet(false);  // +0x44 m_bAuthorizeRagdoll
            if (bp) bp->forcedCategorySet(0x1B);
            p->categorySet(0x1B);
            p->effects().jammerLookSet(true, true);
        }

        jammerPoints_ = t.jammerTeleportPoints;

        // +0xCBC, +0xCC0..+0xCC3 and +0xD2D cleared
        jammerDamage_ = 0.0f;
        cc1_ = jammerSearched_ = jammerDeathHandled_ = false;
        lethalPunch_ = false;
        speedCategory_ = 3;
        rage_ = 1.0f;
        const f32 r = g_zd_RandomTable.next();
        m_JammerTimeBetween2FlickMaxRand = m_JammerTimeBetween2Flick[1] * r;      // +0xCD0
        jammerFlickClock_ = m_JammerTimeBetween2Flick[1] * r;   // +0xCD4
        m_JammerTimeBeforeReappearingMaxRand = m_JammerTimeBeforeReappearing[1] * g_zd_RandomTable.next();  // +0xCC8
        m_JammerTimeBeforeReAttaquingMaxRand = m_JammerTimeBeforeReAttaquing[1] * g_zd_RandomTable.next();  // +0xCCC
    }

    explosive_ = t.explosif;  // +0xD26
    if (explosive_) {
        // The explosive: the stats, walking, not exploded (+0xD27); its zone object (a copy of
        // m_Explosif_EffectZoneObj in +0xD28) and its body's category 0x19
        maxHealth_ = m_Explosif_.health;
        m_DamageFirstattack_Punch = m_Explosif_.punch;
        exploded_ = false;
        speedCategory_ = 1;
        rage_ = 0.0f;
        headshotMultiplierSet(m_Explosif_.headshot);
        explosiveZoneMake();
        if (BaseEnemy_Puppet* p = body()) {
            if (auto* bp = dynamic_cast<BunnyPuppet*>(p)) bp->forcedCategorySet(0x19);
            p->categorySet(0x19);
        }
    }

    spitter_ = t.spitter;  // +0xCD8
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
        speedCategory_ = 1;
        rage_ = 0.0f;
        spitClock_ = 0.0f;
        spitIn_ = spitterSpitTime_[1] * g_zd_RandomTable.next() + spitterSpitTime_[0];
        spitE4_ = false;
        if (BaseEnemy_Puppet* p = body()) {
            if (auto* bp = dynamic_cast<BunnyPuppet*>(p)) bp->forcedCategorySet(0xC);
            p->categorySet(0xC);
            p->steeringMutable().sightSpeedCurveSet(nullptr);
            p->effects().spitterSmokeStart();
        }
    }

    evolvedSet(t.evolved);
    superZombieSet(t.superZombie);
    stuckSet(t.stuckZombie, t.stuckType);  // 0x10099340, the stuck zombie
    screamer_ = t.screamer;  // +0xCEC

    if (screamer_) {
        // The screamer: the stats, walking, the scream's clock and its next time (a draw), his
        // copies forgotten (+0xD0C), the spawners he copies (+0xCF8) and his maximum (+0xD20);
        // his body's category 0x1A, his aura (CharacterVFX 0x10269D50) and its time
        // m_Screamer_TimeWithVFX (+0xD1C, −1: for good)
        maxHealth_ = m_Screamer_.health;
        m_DamageFirstattack_Punch = m_Screamer_.punch;
        headshotMultiplierSet(m_Screamer_.headshot);
        speedCategory_ = 1;
        rage_ = 0.0f;
        screamForced_ = false;
        screamClock_ = 0.0f;
        screamIn_ = screamerTimer_[1] * g_zd_RandomTable.next() + screamerTimer_[0];
        screamerCopies_.clear();
        screamerList_ = t.screamerList;
        screamerMax_ = t.screamerMax;
        if (BaseEnemy_Puppet* p = body()) {
            if (auto* bp = dynamic_cast<BunnyPuppet*>(p)) bp->forcedCategorySet(0x1A);
            p->categorySet(0x1A);
            p->effects().screamerAuraStart();
            screamerVfxIn_ = m_Screamer_TimeWithVFX;
        }
    }

    // The doctor (+0xD2E) substitutes the eye's prompt, button and animation.
    doctor_ = t.doctor;
    if (doctor_) virucideDoctorSetup();
}

void BunnyActor::evolvedSet(bool on) {
    // 0x100960D0: +0xD25 and, when enabled, the evolved stats, speed, rage and full health.
    evolved_ = on;
    if (!on) return;
    maxHealth_ = m_Evolve_.health;
    m_DamageFirstattack_Punch = m_Evolve_.punch;
    speedCategory_ = 3;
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
    speedCategory_ = 3;
    rage_ = 1.0f;
    if (BaseEnemy_Puppet* p = body()) {  // vt+0xA4
        if (auto* bp = dynamic_cast<BunnyPuppet*>(p)) bp->superMapSet();
        p->effects().superLookStart();
    }

    healthSet(healthCoefficient() * maxHealth_, false, true);  // 0x100967E0
    linkTypesSet();
}

void BunnyActor::linkTypesSet() {
    // 0x100975C0: the link types (+0x284: 1, 2, 4, 8, 0x40, 0x80, 0x200; 0x10 and 0x20 more for an
    // evolved or super zombie) and the area masks (+0x294: 0xFF)
    pathLinkTypes_ = {1, 2, 4, 8, 0x40, 0x80, 0x200};
    pathAreaMasks_ = {0xFF};
    if (evolved_ || superZombie_) {
        pathLinkTypes_.push_back(0x10);
        pathLinkTypes_.push_back(0x20);
    }
}

}  // namespace Rabbids
