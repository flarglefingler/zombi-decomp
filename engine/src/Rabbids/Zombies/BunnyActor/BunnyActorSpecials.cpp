#include <cmath>

#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Zombies/BunnyPuppet/BunnyPuppet.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Reflection/Tuning.h"
#include "Rabbids/Behaviours/Zombies/ZombieHitReactions.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Projectiles/effect_base.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Zombies/Spawning/AI_Spawner_Template.h"
#include "Rabbids/Zombies/BunnyController/BunnyController.h"
#include "Rabbids/Puppet/Puppet.h"

// BunnyActorSpecials (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   bunny_actor_specials.cpp           (no class of its own)
//   bunny_actor_explosive.cpp          (no class of its own)
//   bunny_actor_jammer.cpp             (no class of its own)
//   bunny_actor_screamer.cpp           (no class of its own)
//   bunny_actor_spitter.cpp            (no class of its own)

namespace Rabbids {

// rabbids::BunnyActor's special types: what the spawner's tuning makes of a zombie (0x100994A0's
// blocks: the armored, radar jammer, explosive, spitter, evolved, super and screamer zombies and
// the doctor) and the link types its paths may take (0x100975C0). Each type's behaviours are in
// their own files. docs/gameplay/zombie_types.md.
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

// rabbids::BunnyActor's explosive zombie: its zone object's copy (the take's and the start's), the
// paf receiver's trigger (0x10097F20's branch), the explosion (0x10096150) and the gas leak (vt+0x50's
// part, 0x10094640). docs/gameplay/zombie_types.md 6.
namespace {
constexpr u32 kSpine = 0x530EC1CB, kHead = 0x07C159A2, kNeck = 0x8023796D;
constexpr u32 kLeftForeArm = 0x89B93A80, kRightForeArm = 0x7257A1AA, kLeftLeg = 0x060DF401, kRightLeg = 0x863D09FC;

}  // namespace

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
    if (enemyPuppet() && !(paf.type & 0x8000)) bone = pafBone(paf.parts);
    bool ok = bone != kHead && bone != kNeck;
    if (!m_Explosif_ExplodeOnMembersShoot)
        ok = ok && bone != kLeftForeArm && bone != kRightForeArm && bone != kLeftLeg && bone != kRightLeg;
    if (!m_Explosif_ExplodeOnPush) ok = ok && !(paf.type & 0x8000) && paf.weaponType != 9;
    const bool melee = paf.weaponType == 6 || paf.weaponType == 0x15 || paf.weaponType == 0x16;
    const u32 t = paf.type;
    if (!(((t >> 12) | (t >> 9)) & 1) && !(t != 0x8020 && (melee || ok))) return false;
    if (paf.f50) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        if (OBJ* o = ai.SCR_ObjRefResolve(paf.f50)) ai.OBJ_DestroyRequest(o);
    }

    explode();  // 0x10096150
    paf.type = 0x80000;
    return true;
}

void BunnyActor::explode() {
    // 0x10096150: once (not with +0xD27), with a live copy in +0xD28
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* zone = explosiveZone_ ? ai.SCR_ObjRefResolve(explosiveZone_) : nullptr;
    if (!zone || exploded_) return;

    // (the puppet's CharacterVFX's stuck projectiles destroyed, 0x102697F0: [I] its list is
    // empty, no weapon sticks here)
    const Gear::Vec3 p = object->posGet();  // vt+0x18
    zone->posSet(&p);                       // vt+0x1C

    // Its AI (OBJ_MDFGet 0x45, ai::EngineInterface vt+0x2C), an Effect_Explosion: applied (vt+0x58:
    // the offset (0, 0, 1), an empty record (0x1003B670), deleting its projectile, no owner, weapon
    // type −1, no projectile, 0, 1) and started (vt+0x7C)
    if (Effect_Base* fx = instanceOf<Effect_Base>(zone)) {
        fx->apply({0.0f, 0.0f, 1.0f}, WeaponPafRecord{}, true, nullptr, -1, nullptr, 0, true);
        fx->effectStart();
    }

    exploded_ = true;  // +0xD27
}

void BunnyActor::gasLeakUpdate(f32 d) {
    // vt+0x50's part (0x10094640): an explosive with a puppet hisses (0x10097D50) unless decaying
    // (+0xE8B, 0x10095F60), exploded or the player at m_Explosif_DistanceToStopSound
    // (+0x4E4) or beyond
    if (!explosive_) return;
    auto* bp = dynamic_cast<BunnyPuppet*>(body());  // vt+0xA4
    if (!bp) return;
    bp->gasLeakSet(!(decaying_ || exploded_ || m_Explosif_DistanceToStopSound <= d));
}

// rabbids::BunnyActor's radar jammer (docs/gameplay/zombie_types.md 8): the damage that sends her
// away, her teleport points and draws, the torch's flicker (and every other zombie's clearing it),
// whether the enemy manager still counts her.
void BunnyActor::healthSet(f32 value, bool head, bool notify) {
    // 0x10097500 (vt+0xE0): a jammer adds every loss that doesn't kill to +0xCBC; then the Actor's
    // (0x10255280); a loss that kills takes its sonar entry out of the players list's (0x101F12C0)
#pragma clang fp contract(off)
    if (m_RadarJammer_Enabled && value < health() && 0.0f < value) jammerDamage_ = (health() - value) + jammerDamage_;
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
    std::vector<OBJ*> out;
    for (u32 key : jammerPoints_)
        if (OBJ* o = g_ai_EngineInterface->levelObjectGet(key)) out.push_back(o);

    return out;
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

void BunnyActor::jammerTorchUpdate(PlayableActor& player, f32 d, f32 dt) {
    // vt+0x50's part (0x10094640), `d` the distance to the player
#pragma clang fp contract(off)
    if (!m_RadarJammer_Enabled || jammerDeathHandled_) {
        // Every other zombie (and a jammer whose death is handled) clears the player's jammer
        // curve (+0xEB8 −1; its clock 0 when one was set): docs/known-bugs.md #90
        player.jammerCurveClear();
        return;
    }

    // Within her radius (0x100982E0: m_RadarJammer_Radius while her death isn't handled), the DRC manager's
    // jamming with her object and type (0x102AC2E0, called twice)
    if (d < m_RadarJammer_Radius) {
        if (DRCManager* drc = DRCManager::instance()) {
            drc->jam(object, m_JammerType);
            drc->jam(object, m_JammerType);
        }
    }

    if (d <= m_JammerRadiusNotToFlick) {
        player.jammerCurveClear();  // 0x10096300
    } else if (!player.jammerCurveRunning()) {  // 0x10097A20
        // Her flicker's clock (+0xCD4); past m_JammerTimeBetween2Flick plus its draw (+0xCD0): a new
        // draw (0x10013170(0, MaxRand)) and one of the three curves by the generator (0x100962C0)
        jammerFlickClock_ = jammerFlickClock_ + dt;
        if (m_JammerTimeBetween2Flick[0] + m_JammerTimeBetween2FlickMaxRand < jammerFlickClock_) {
            jammerFlickClock_ = 0.0f;
            m_JammerTimeBetween2FlickMaxRand = (m_JammerTimeBetween2Flick[1] - 0.0f) * g_zd_RandomTable.next() + 0.0f;
            player.jammerCurveStart(randomRange(0, 3));
        }
    } else {
        jammerFlickClock_ = 0.0f;
    }
}

// rabbids::BunnyActor's screamer (docs/gameplay/zombie_types.md 9): when he may scream, the clock
// rearmed after it, the spawners his scream copies and the copies he keeps, the auras' time, and a
// sleeper's waking.
bool BunnyActor::screamDue(f32 d) const {
    // 0x100B29B0: alive; forced (+0xCED), or his clock (+0xCF0) past its time (+0xCF4) with the
    // target beyond m_Screamer_NoScreamRadius; his first puppet not crawling (4), his copies
    // (+0xD10) fewer than his maximum (+0xD20), not crossing a link (0x10255390(1)), and not eating,
    // lying or on a ladder (7, 2, 3)
    if (!(0.0f < health())) return false;
    if (!screamForced_ && !(screamIn_ <= screamClock_ && m_Screamer_NoScreamRadius < d)) return false;
    const Puppet* first = puppet_ ? puppet_->puppetOfKind(0) : nullptr;  // vt+0x94(0)
    if (!first) return false;
    if (first->category(4) || !(screamerCopies_.size() < screamerMax_) || crossing(true)) return false;

    return !first->category(7) && !first->category(2) && !first->category(3);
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
        OBJ* o = g_ai_EngineInterface->levelObjectGet(key);
        if (!o) return false;
        out.push_back(o);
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
            const AI_Spawner_Template* s = copy ? instanceOf<AI_Spawner_Template>(copy) : nullptr;
            if (!s || (s->status() != -1 && !s->liveZombie())) {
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
            if (BaseEnemy_Puppet* p = body()) p->effects().screamerAuraStop();
        }
    }
}

bool BunnyActor::sleeperWake() {
    // 0x100963E0 (its brain's part: bunny_controller_scream.cpp)
    return controller_ && controller_->sleeperWake();
}

// rabbids::BunnyActor's spitter (docs/gameplay/zombie_types.md 5): its range and its spit test
// (the brain's engage branch, bunny_controller_states.cpp) and the clock's rearm (state 0x1D).
bool BunnyActor::spitRange(f32 d) {
    // 0x10098FF0
    if (!spitE4_) {
        if (d < m_Spitter_CloseRangeAttackRadius) spitE4_ = true;  // +0x518
    } else if (m_Spitter_LongRangeSpitRadius <= d) {              // +0x514
        spitE4_ = false;
    }

    return !spitE4_ && d < m_Spitter_TooFarToSpitRadius && !crossing(true);  // +0x50C, 0x10255390(1)
}

bool BunnyActor::canSpit(Entity* target) {
    // 0x10098DB0
#pragma clang fp contract(off)
    if (!(spitIn_ <= spitClock_)) return false;  // +0xCE0, +0xCDC
    if (!target || crossing(true)) return false;

    // The puppet (vt+0x94(0)) crawling, eating, lying or on a ladder (0x102720B0)
    if (puppet_ && (puppet_->category(4) || puppet_->category(7) || puppet_->category(2) || puppet_->category(3)))
        return false;
    const Gear::Vec3 te = target->eye();  // vt+0x5C
    const Gear::Vec3 oe = eye();
    const Gear::Vec3 d{te.x - oe.x, te.y - oe.y, te.z - oe.z};
    const Gear::Vec3 s = object->sightGet();  // vt+0x2C

    if (!(0.0f < s.y * d.y + s.x * d.x + s.z * d.z)) return false;

    // The ray from the own eye to the target's (0x1003C1C0: the default mask 0x52801)
    physics::Interface& phys = *g_physics_Interface;
    physics::QueryParams* q = phys.queryParamsNew();
    physics::Ray* r = phys.rayNew();

    r->set(&oe, &d);  // vt+8
    if (puppet_) q->ignoreObject(puppet_->object);  // vt+0xC
    if (Puppet* tp = target->puppet(); tp && tp->object) q->ignoreObject(tp->object);
    r->commit();
    q->commit();
    physics::Result* res = phys.castRayWorld(0, phys.worldGet(0), r, 1, q);  // 0x1003CAA0(1, 0)
    phys.queriesRun(0);
    const bool clear = !res || res->countGet() == 0;
    if (res) phys.resultRelease(res);
    phys.queryParamsRelease(q);  // 0x1003C1F0
    phys.rayRelease(r);

    return clear;
}

void BunnyActor::spitRearm() {
    // 0x100B8A30's tail: +0xCDC = 0, +0xCE0 = a draw × m_Spitter_RandomTimeBetweenTwoSpits +
    // m_Spitter_TimeBetweenTwoSpits
    spitClock_ = 0.0f;
    spitIn_ = spitterSpitTime_[1] * g_zd_RandomTable.next() + spitterSpitTime_[0];
}

}  // namespace Rabbids
