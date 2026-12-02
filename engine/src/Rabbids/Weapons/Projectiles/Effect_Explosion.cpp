#include "Rabbids/Weapons/Projectiles/Effect_Explosion.h"
#include "Rabbids/Coop/CoopLink.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Managers/GameMaterialManagers.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Effects/SFX_ParticuleAutoDestroy.h"
#include "Rabbids/Effects/LightEffects.h"

// Effect_Explosion (source): the zone effect of the explosions and the lasting fires.
// rabbids::Effect_Explosion is the zone effect the grenade, the explosive zombie, the spitter's puddle, the molotov
// and the flare make: an explosion (zone type 1) hurts what it overlaps once, a lasting zone (type 2) grows to its
// reach and hurts every few seconds until its duration is out. The molotov (weapon type 0x52) first lets its burning
// liquid fall (state 7) before the zone is deployed (state 8). The states are the Effect_Zone machine's delegates.
// Was: effect_explosion.cpp (the zone, the water test, the paf pass), effect_explosion_molotov.cpp (state 7, the
// falling fire).
// Spec: docs/gameplay/zombie_types.md 5.3 and 6.3, docs/gameplay/throwables.md, docs/formats/physics.md.

namespace Rabbids {

namespace {

constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

// The weapon types of the throwables (docs/gameplay/throwables.md)
constexpr i32 kWeaponTypeGrenade = 0x51;  // the grenade (its paf type is kPafTypeGrenade)
constexpr i32 kWeaponTypeMolotov = 0x52;  // the molotov: the falling fire of state 7 (0x1003FE70)
constexpr i32 kWeaponTypeFlare = 0x55;  // the flare: a lasting zone that is never destroyed on state 9 (0x1003F220)
constexpr i32 kWeaponTypeMine = 0x12F;  // the mine (docs/gameplay/throwables.md 7)

// m_Explosion_ZoneEffect_Type (0x10042610)
constexpr i32 kZoneTypeExplosion = 1;  // one damage pass (the explosive zombie's, the grenade's)
constexpr i32 kZoneTypeLasting = 2;  // a zone that grows and lasts (the spitter's puddle, the molotov's fire)

// The events the Effect_Zone machine's root takes (header: 6, 7 and 8 lead to the states 7, 8 and 9)
constexpr i32 kEventWait = 6;  // after m_Explosion_WaitBeforeExplode (0x100414A0)
constexpr i32 kEventDeploy = 7;  // the zone starts at once
constexpr i32 kEventEnd = 8;  // the zone is out (0x10043320, 0x1003EE70)

// The paf types this effect sends (0x10041610) and sets (0x1003E600)
constexpr u32 kPafTypeExplosionZone = 0x1000;  // the zone's paf type, set by the constructor (+0x68, 0x1003E600)
constexpr u32 kPafTypeGrenade = 0x1001;  // the grenade's explosion (docs/gameplay/throwables.md)
constexpr u32 kPafTypeExplosion = 0x1002;  // an explosion (docs/gameplay/zombie_types.md 5.3)
constexpr u32 kPafTypeGpeFirstPass = 0x1004;  // [I] a GPE's or a molotov's first pass (the shake still pending)

// fire (docs/gameplay/zombie_types.md): the later passes of a GPE or molotov
constexpr u32 kPafTypeFire = 0x200;
constexpr u32 kPafTypeSpitter = 0x10002;  // [I] the spitter's puddle

// The player's entity type (Entity::type: 0x15 the player, 9 the zombies)
constexpr i32 kEntityTypePlayer = 0x15;

// The water test and the ground snap's rays (0x10040A00, 0x10040E50)
constexpr i32 kQueryContextProbes = 2;  // [I] the query context the probe rays are cast in
constexpr i32 kQueryContextCombat = 0;  // [I] the query context the sight rays and the impulse sphere are cast in
constexpr u32 kQueryMaskWater = 0x40000;  // the water surfaces (the high probe, 0x10040A00)
constexpr u32 kQueryMaskNearGround = 1;  // the ground under the effect (the low probe, 0x10040A00)
constexpr u32 kQueryMaskDefault = 0x52801u;  // the default mask of the ray queries (0x10040E50, 0x1003FE70)
constexpr u32 kQueryMaskDefaultOut = 0x6000u;  // the bits the ground snap and the molotov's rays take out of it
constexpr u32 kQueryMaskSight = 0x801;  // the sight test to an object (0x10041610)
constexpr u32 kQueryMaskImpulse = 0x110800;  // the bodies the impulse reaches (0x100407A0)
constexpr f32 kWaterProbeHeight = 15.0f;  // the high probe starts 15 m above the effect ...
constexpr f32 kWaterProbeDrop = -30.0f;  // ... and goes down 30 m
constexpr f32 kWaterLowProbeHeight = 0.25f;  // the low probe starts 0.25 m above ...
constexpr f32 kWaterLowProbeDrop = -0.5f;  // ... and goes down 0.5 m
constexpr f32 kWaterSurfaceLift = 0.025f;  // the base effect's copy sits 2.5 cm over the water
constexpr f32 kGroundProbeHeight = 0.1f;  // the ground snap's ray starts 10 cm above the copy ...
constexpr f32 kGroundProbeDrop = -5.0f;  // ... and goes down 5 m
constexpr i32 kProbeMaxHits = 1;  // the probes keep one hit

// The material ids the water surface reports (sound ids, vt+0xC of the cast hit: 0x10040A00)
constexpr u32 kWaterSurface12 = 0x12;  // a water surface (the base's splash 0x4BD038BC)
constexpr u32 kWaterSurface13 = 0x13;  // a water surface (the base's splash 0x4BD038BC)
constexpr u32 kWaterSurface14 = 0x14;  // a water surface (the base's splash 0x4B9000AC)

// The water splashes the base effect plays on the surface (m_EffectBase_SFX_Template, 0x10040A00)
constexpr u32 kSplashTemplateOn14 = 0x4B9000AC;  // on material 0x14
constexpr u32 kSplashTemplateOnOther = 0x4BD038BC;  // on materials 0x12 and 0x13

// The kit items of the sounds (the zombie-type kit of docs/gameplay/zombie_types.md 5.3, 6.3)
constexpr i32 kSoundItemExplosionClose = 3;  // the explosion within kCloseSoundDistanceSquared of the player
constexpr i32 kSoundItemExplosionFar = 4;  // the explosion farther away
constexpr i32 kSoundItemLoop = 5;  // the lasting zone's loop

// played on the player when the explosion reaches it and its health stays above the curve's damage
constexpr i32 kSoundItemPlayerInReach = 6;
constexpr i32 kSoundItemMolotovClose = 10;  // the molotov's fall, within 9 m of the player (0x1003FE70)
constexpr i32 kSoundItemMolotovFar = 11;  // the molotov's fall, farther away
constexpr f32 kCloseSoundDistanceSquared = 81.0f;  // 9 m, squared: the close / far sound limit (3D)
constexpr u32 kSoundFlagsAll = 0xFFFFFFFFu;  // the play flags of the untracked lists (all bits)

// The modifiers and parameters the persistent effects and the flare use (MDF_Geti / MDF_Seti, MATANIM_SetInt)
constexpr i64 kMdfVisual = 3;  // [I] the modifier class that carries the materials (OBJ_MDFGet)
constexpr i64 kMdfParticles = 10;  // the particle systems (OBJ_MDFGet, 0x1003F220)
constexpr i64 kParticleSubSystemCount = 0x32;  // MDF_Geti: how many sub-systems the system has
constexpr i64 kParticleSubSystemId = 0x33;  // MDF_Geti: the id of one sub-system
constexpr i64 kParticleSubSystemStop = 0x3D;  // MDF_Seti: stops one sub-system
constexpr i32 kMaterialLayer1 = 1;  // the flare's material layer (0x1003EE70)
constexpr i64 kMaterialLayerEnable = 0x10000001;  // MATANIM_SetInt: a layer on or off (Abi/AiFunctionTable.h)

// The objects the paf pass looks at (0x10041610): filters through SCR_AddFilter (filter, class), at most 16
constexpr i64 kOverlapFilterA = 0x10001;  // the filter of the body zones (class 0x13)
constexpr i64 kOverlapFilterAClass = 0x13;  // class 0x13: the zones
constexpr i64 kOverlapFilterB = 0x90001;  // the second filter of the body zones (class 0xD)
constexpr i64 kOverlapFilterBClass = 0xD;  // class 0xD
constexpr i32 kMaxOverlapObjects = 16;  // the zone's overlap list
constexpr i32 kMaxOverlapShapes = 16;  // the impulse sphere's overlap list (0x100407A0)
constexpr i32 kSightMaxHits = 4;  // hits the sight ray keeps
constexpr f32 kSightLift = 0.5f;  // the sight ray starts 0.5 m above the zone's centre
constexpr f32 kSightLiftWithoutBounds = 0.1f;  // the target's point 0.1 m up when it has no bounding centre
constexpr f32 kNoMaterialPenetration = 100.0f;  // the penetrating coefficient used without a material manager

// The shake the player gets in an explosion (0x10041610 / 0x102DB610)
constexpr i32 kShakeChannel = 0x16;  // the shake's channel (PlayableActor::shakeAdd)
constexpr i32 kMaxPlayers = 4;  // the player slots visited

// The impulse of the prop physics (0x100407A0)
constexpr f32 kImpulseFalloff = 0.3f;  // the impulse loses 30% at the radius

// The flare (weapon type 0x55: 0x1003EE70, 0x1003EDF0)
constexpr f32 kFlareEndSeconds = 60.0f;  // the flare's zone is destroyed once its end counted 60 s

// The molotov's fall (state 7, 0x1003FE70)
constexpr f32 kMolotovSetBack = 0.5f;  // the effect moves half a metre back along the offset
constexpr f32 kMolotovWallRayStart = 0.25f;  // the wall ray starts 0.25 m along the offset back
constexpr f32 kMolotovWallRayExtra = 1.75f;  // the wall ray goes back 1.75 + 1 = 2.75 m
constexpr f32 kMolotovFloorRayLift = 0.1f;  // the floor ray starts 10 cm above the effect ...
constexpr f32 kMolotovFloorRayDrop = -20.0f;  // ... and goes down 20 m

bool nonZero(Gear::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }

Gear::Vec3 unit(Gear::Vec3 v) {
    const f32 inverse = 1.0f / std::sqrt(v.y * v.y + v.x * v.x + v.z * v.z);

    return {inverse * v.x, inverse * v.y, inverse * v.z};
}

// The player 0's actor (0x102DBCF0(0): the player slot's +0x44)
PlayableActor* player0() {
    PlayerManager* players = PlayerManager::instance();
    Player* player = players ? players->slot(0) : nullptr;

    return player ? player->actor : nullptr;
}

// A curve's value at x within its reach (MTH_FloatCurveMaxXGet), 0 past it or without one
f32 curveWithin(MathCurve* curve, f32 x) {
    if (!curve) return 0.0f;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatCurveMaxXGet(curve) < x) return 0.0f;

    return ai.MTH_FloatCurve(curve, x);  // 0x10011490
}

}  // namespace

Effect_Explosion::Effect_Explosion(const reflx::View& values)
    : Effect_Zone(values.base("rabbids::Effect_Zone"), kClassName) {
    // 0x1003E600 (the paf's type +0x68 = 0x1000), the fields 0x10042610 registers.
    pafType_ = kPafTypeExplosionZone;
    Tuning field(values, kClassName);
    m_VFX_Falling = field.readKey("m_VFX_Falling");
    m_VFX_ExploGlasse = field.readKey("m_VFX_ExploGlasse");
    m_Explosion_WaitBeforeExplode = field.readFloat("m_Explosion_WaitBeforeExplode");
    m_Explosion_FromGPE = field.readBool("m_Explosion_FromGPE");
    m_Explosion_FromSpitter = field.readBool("m_Explosion_FromSpitter");
    m_Explosion_FromExposiveZombie = field.readBool("m_Explosion_FromExposiveZombie");
    m_GenerateAoEPhysic = field.readInt("m_GenerateAoEPhysic");
    m_ForceImpulsionMaximum = field.readFloat("m_ForceImpulsionMaximum");
    m_RadiusImpulsionMax = field.readFloat("m_RadiusImpulsionMax");
    m_Explosion_Detection = field.readInt("m_Explosion_Detection");
    m_Explosion_ZoneEffect_Type = field.readInt("m_Explosion_ZoneEffect_Type");
    m_Explosion_SpeedDeployement = field.readFloat("m_Explosion_SpeedDeployement");
    auto timer = [&](const char* name) {
        Timer result;
        Tuning timerFields(values.structField(name), "rabbids::EffectZone_Timer");
        result.duration = timerFields.readFloat("m_EffectZone_Duration");
        result.start = timerFields.readBool("m_EffectZone_Start");
        result.current = timerFields.readFloat("m_EffectZone_CurrentTimer");

        return result;
    };

    for (size_t i = 0, n = values.arraySize("m_ShakeCams"); i < n; ++i) {
        Tuning entry(values.element("m_ShakeCams", i), "Effect_Explosion.m_ShakeCams");
        m_ShakeCams.push_back({entry.readFloat("m_radius"), entry.readInt("m_shake")});
    }

    m_ExploDuration_PersistantDuration = timer("m_ExploDuration_PersistantDuration");
    m_ExploDuration_TimerEachPaf = timer("m_ExploDuration_TimerEachPaf");
    for (size_t i = 0, n = values.arraySize("m_ListSfxZonePersistante"); i < n; i++) {
        Tuning persistent(values.element("m_ListSfxZonePersistante", i), "rabbids::SfxZonePersistante");
        m_ListSfxZonePersistante.push_back(
            {persistent.readVec3("m_Offset"), persistent.readBool("m_OrientionZObject"), persistent.readKey("m_Sfx")});
    }
}

void Effect_Explosion::reset() {
    // 0x100423A0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Effect_Zone::reset();  // 0x1003D9D0

    // (+0x264's reference released)
    flareLayerEnabled_ = false;  // +0x238
    cooling_.clear();  // +0x19C
    copies_.clear();  // +0x22C
    waitTime_ = waitElapsed_ = 0.0f;  // +0x214 / +0x21C
    waiting_ = false;  // +0x218

    // (+0x224's reference released)
    zoneCurrent_ = 0.0f;  // +0x240
    radius_ = 1.0f;  // +0x248
    shakePending_ = true;  // +0x255
    sounds_.init(object);  // 0x10039B30
    oneShots_ = {{-1}, -1};  // +0x1EC, 0x10039B10: untracked

    // R: the larger reach of the player's curve and the zombies'
    const f32 playerReach = m_Zone_DamageByDistancePC ? ai.MTH_FloatCurveMaxXGet(m_Zone_DamageByDistancePC) : 0.0f;
    f32 reach = m_Zone_DamageByDistance ? ai.MTH_FloatCurveMaxXGet(m_Zone_DamageByDistance) : 0.0f;
    if (reach <= playerReach) reach = playerReach;
    radius_ = reach;

    // The impulse radius: m_RadiusImpulsionMax, or without one (-1) the reach times 0.5 times 2.5 (0x100423A0)
    radiusImpulse_ = m_RadiusImpulsionMax == -1.0f ? reach * 0.5f * 2.5f : m_RadiusImpulsionMax;  // +0x24C

    // The zone's size: R for an explosion, 0.1 otherwise
    const Gear::Vec3 size = m_Explosion_ZoneEffect_Type == kZoneTypeExplosion ? Gear::Vec3{reach, reach, reach}
                                                                              : Gear::Vec3{0.1f, 0.1f, 0.1f};
    if (zone_) ai.ZDE_SizeSet(zone_, &size);
}

void Effect_Explosion::effectStart() {
    // 0x100414A0
    // Ours (co-op, docs/after-finishing/coop.md 12.23): a guest's own is not started; the host names its own to the guests
    if (CoopLink::explosionDropped(*this)) return;
    if (CoopLink::host()) {
        Gear::Mat4 matrix;
        object->matrixGetM44(&matrix);
        CoopLink::explosionSend(object->saveKeyGet(), matrix, offset_, record_.position, record_.normal, weaponType_);
    }

    waitTime_ = m_Explosion_WaitBeforeExplode;
    if (0.0f < waitTime_) {
        waiting_ = true;
        machine_.post(kEventWait);
    } else {
        waiting_ = false;
        machine_.post(kEventDeploy);
    }
}

void Effect_Explosion::finish() {
    // 0x10043320
    machine_.post(kEventEnd);
}

void Effect_Explosion::tick(f32 dt) {
    // 0x1003EDC0
    timersUpdate(dt);
    Effect_Zone::tick(dt);
}

void Effect_Explosion::timersUpdate(f32 dt) {
    // 0x100414F0
    if (m_ExploDuration_PersistantDuration.start)
        m_ExploDuration_PersistantDuration.current = dt + m_ExploDuration_PersistantDuration.current;
    if (!m_ExploDuration_TimerEachPaf.start) return;

    for (size_t i = 0; i < cooling_.size();) {
        cooling_[i].time = cooling_[i].time + dt;
        if (cooling_[i].time <= m_ExploDuration_TimerEachPaf.duration) {
            i++;
        } else {
            cooling_.erase(cooling_.begin() + i64(i));
        }
    }

    m_ExploDuration_TimerEachPaf.current = m_ExploDuration_TimerEachPaf.current + dt;
}

void Effect_Explosion::effectsMake() {
    // 0x100413E0
#pragma clang fp contract(off)
    if (!m_Explosion_FromExposiveZombie) waterTest();
    Effect_Base::effectsMake();  // 0x1003BBE0
    if (onWater_ && weaponType_ != kWeaponTypeMolotov && weaponType_ != kWeaponTypeFlare && sfxCopy_) {
        const Gear::Vec3 position{waterSurface_.x + kUp.x * kWaterSurfaceLift,
                                  waterSurface_.y + kUp.y * kWaterSurfaceLift,
                                  waterSurface_.z + kUp.z * kWaterSurfaceLift};

        sfxCopy_->posSet(&position);  // vt+0x1C
    }
}

void Effect_Explosion::waterTest() {
    // 0x10040A00
#pragma clang fp contract(off)
    onWater_ = false;  // +0x254
    waterSurface_ = {};  // +0x258
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* projectile = ai.SCR_ObjRefResolve(projectile_);  // +0x6C
    if (weaponType_ == kWeaponTypeMolotov || weaponType_ == kWeaponTypeFlare) return;
    physics::Interface& phys = *g_physics_Interface;
    struct Query {
        physics::Ray* ray;
        physics::QueryParams* params;
        physics::Result* result = nullptr;
    };

    Query queries[2];
    for (Query& query : queries) {
        query.params = phys.queryParamsNew();
        query.ray = phys.rayNew();
    }

    Query& highProbe = queries[0];
    Query& lowProbe = queries[1];
    const Gear::Vec3 position = object->posGet();

    // From 15 m above down 30 m, the water mask 0x40000
    {
        const Gear::Vec3 from{kUp.x * kWaterProbeHeight + position.x, position.y + kUp.y * kWaterProbeHeight,
                              position.z + kUp.z * kWaterProbeHeight};
        const Gear::Vec3 delta{kUp.x * kWaterProbeDrop, kUp.y * kWaterProbeDrop, kUp.z * kWaterProbeDrop};

        highProbe.ray->set(&from, &delta);
        if (projectile) highProbe.params->ignoreObject(projectile);
        highProbe.params->queryMaskSet(kQueryMaskWater, 0);
        highProbe.ray->commit();
        highProbe.params->commit();
        highProbe.result =
            phys.castRayWorld(kQueryContextProbes, phys.worldGet(0), highProbe.ray, kProbeMaxHits, highProbe.params);
    }

    // From 0.25 m above down 0.5 m, mask 1
    {
        const Gear::Vec3 from{kUp.x * kWaterLowProbeHeight + position.x, position.y + kUp.y * kWaterLowProbeHeight,
                              position.z + kUp.z * kWaterLowProbeHeight};
        const Gear::Vec3 delta{kUp.x * kWaterLowProbeDrop, kUp.y * kWaterLowProbeDrop, kUp.z * kWaterLowProbeDrop};

        lowProbe.ray->set(&from, &delta);
        if (projectile) lowProbe.params->ignoreObject(projectile);
        lowProbe.params->queryMaskSet(kQueryMaskNearGround, 0);
        lowProbe.ray->commit();
        lowProbe.params->commit();
        lowProbe.result =
            phys.castRayWorld(kQueryContextProbes, phys.worldGet(0), lowProbe.ray, kProbeMaxHits, lowProbe.params);
    }

    phys.queriesRun(kQueryContextProbes);
    if (highProbe.result && highProbe.result->countGet() != 0) {
        const physics::CastHit* water = highProbe.result->hitGet(0);
        const u32 material = water->materialGet();  // vt+0xC
        if (material == kWaterSurface14 || material == kWaterSurface12 || material == kWaterSurface13) {
            bool under = false;
            if (lowProbe.result && lowProbe.result->countGet() != 0)
                under = lowProbe.result->hitGet(0)->position.z > water->position.z;
            if (!under) {
                onWater_ = true;
                waterSurface_ = water->position;

                // The base effect: a water splash (+0x30)
                m_EffectBase_SFX_Template = material == kWaterSurface14 ? kSplashTemplateOn14 : kSplashTemplateOnOther;
            }
        }
    }

    // 0x1003EC90(3): released, last to first
    for (int i = 1; i >= 0; i--) {
        if (queries[i].result) phys.resultRelease(queries[i].result);
        phys.queryParamsRelease(queries[i].params);
        phys.rayRelease(queries[i].ray);
    }
}

// The giant of the file (111 lines, under the cut limit): the original's own order, left whole.
void Effect_Explosion::state8Enter() {
    // 0x1003F3A0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    flareLayerEnabled_ = false;  // +0x238
    endTime_ = 0.0f;  // +0x23C
    shakePending_ = true;

    // The base effect's projector: along −(its Z + the offset's direction), or −Z
    auto projectorDir = [&](OBJ* copy) {
        Gear::Vec3 direction;
        if (nonZero(offset_)) {
            offset_ = unit(offset_);  // (kept: +0xD4)
            const Gear::Vec3 banking = copy->bankingGet();
            direction = {offset_.x + banking.x, banking.y + offset_.y, banking.z + offset_.z};
            if (nonZero(direction)) direction = unit(direction);
        } else {
            direction = copy->bankingGet();
        }

        return Gear::Vec3{direction.x * -1.0f, direction.y * -1.0f, direction.z * -1.0f};
    };

    if (sfxCopy_) {
        const Gear::Vec3 projector = projectorDir(sfxCopy_);
        if (SFX_ParticuleAutoDestroy* particles = instanceOf<SFX_ParticuleAutoDestroy>(sfxCopy_))
            particles->directionSet(projector);
        if (GFX_LightAnim* light = instanceOf<GFX_LightAnim>(sfxCopy_)) light->directionSet(projector);  // 0x1003E4C0
    }

    if (zone_) zoneCurrent_ = ai.ZDE_SizeGet(zone_);  // +0x240
    deployTime_ = 0.0f;  // +0x250
    waiting_ = false;  // +0x218
    PlayableActor* player = player0();
    const Gear::Vec3 zonePosition = object->posGet();
    const Gear::Vec3 playerPosition = player && player->object ? player->object->posGet() : Gear::Vec3{};
    const Gear::Vec3 fromPlayer{zonePosition.x - playerPosition.x, zonePosition.y - playerPosition.y,
                                zonePosition.z - playerPosition.z};

    if (m_Explosion_ZoneEffect_Type == kZoneTypeLasting) {
        // The loop (item 5), the timers, the persistent effects
        sounds_.play(loop_, kSoundItemLoop, object, 0, false, i64(kSoundFlagsAll), -1, -1, 0);
        m_ExploDuration_TimerEachPaf.current = m_ExploDuration_TimerEachPaf.duration;  // +0x174 = +0x16C
        m_ExploDuration_PersistantDuration.start = true;
        m_ExploDuration_PersistantDuration.current = 0.0f;
        m_ExploDuration_TimerEachPaf.start = true;
        for (const Persistant& persistent : m_ListSfxZonePersistante) {
            OBJ* templateObject = persistent.sfx ? g_ai_EngineInterface->objectGet(persistent.sfx) : nullptr;
            if (!templateObject) continue;
            OBJ* copy;
            if (!persistent.oriented) {
                const Gear::Vec3 position{persistent.offset.x + zonePosition.x, zonePosition.y + persistent.offset.y,
                                          zonePosition.z + persistent.offset.z};
                copy = ai.OBJ_DuplicatePosSet(templateObject, &position);
            } else {
                copy = ai.OBJ_DuplicatePosSet(templateObject, &zonePosition);

                // Its Z the zone's banking, Y its sight (vt+0x38: 0xB63390, as OBJ_BankingSet)
                const Gear::Vec3 banking = object->bankingGet();
                const Gear::Vec3 sight = object->sightGet();
                ai.OBJ_BankingSet(copy, &banking, &sight);

                // Then moved along its Z by the offset's z
                const f32 along = persistent.offset.z;
                const Gear::Vec3 copyBanking = copy->bankingGet();
                const f32 moveX = along * copyBanking.x;
                const f32 moveZ = copyBanking.z * along;
                const f32 moveY = copyBanking.y * along;
                const Gear::Vec3 copyPosition = copy->posGet();
                const Gear::Vec3 moved{moveX + copyPosition.x, copyPosition.y + moveY, copyPosition.z + moveZ};

                copy->posSet(&moved);
            }

            ai.OBJ_ControlApplySet(copy, 1);
            ai.OBJ_ControlRenderSet(copy, 1);
            const Gear::Vec3 projector = projectorDir(copy);
            if (SFX_ParticuleAutoDestroy* particles = instanceOf<SFX_ParticuleAutoDestroy>(copy))
                particles->directionSet(projector);
            if (GFX_LightAnim* light = instanceOf<GFX_LightAnim>(copy)) {
                light->directionSet(projector);
                light->durationSet(m_ExploDuration_PersistantDuration.duration);  // 0x1003F3A0
            }

            copies_.push_back(copy);
        }
    }

    if (!m_Effect_OrientationPositionFromProjectile) {
        if (!onWater_) {
            groundSnap();  // 0x10040E50
        } else if (sfxCopy_) {
            const Gear::Vec3 sight = sfxCopy_->sightGet();
            ai.OBJ_BankingSet(sfxCopy_, &kUp, &sight);  // vt+0x38(up, its sight)
        }
    }

    const f32 distanceSquared = fromPlayer.y * fromPlayer.y + fromPlayer.x * fromPlayer.x + fromPlayer.z * fromPlayer.z;
    if (!onWater_ || m_Explosion_FromGPE) {
        sounds_.play(oneShots_,
                     distanceSquared <= kCloseSoundDistanceSquared ? kSoundItemExplosionClose : kSoundItemExplosionFar,
                     object, 0, false, i64(kSoundFlagsAll), -1, -1, 0);
    } else {
        if (AIManager* manager = AIManager::instance())
            if (SoundManager* sound = manager->sound()) sound->explosionWater(object);
    }

    // The player within R and its health above the player's curve there: item 6 on the player
    if (distanceSquared < radius_ * radius_ && player) {
        const f32 distance = std::sqrt(distanceSquared);
        const f32 damage = curveWithin(m_Zone_DamageByDistancePC, distance);
        if (0.0f < player->health() - damage)
            sounds_.play(oneShots_, kSoundItemPlayerInReach, player->object, 0, false, i64(kSoundFlagsAll), -1, -1, 0);
    }

    // 0x1003F3A0: the exploding zombie's weapon type is -1, so it does not enter this path.
    if (m_GenerateAoEPhysic &&
        (m_Explosion_FromGPE || weaponType_ == kWeaponTypeGrenade || weaponType_ == kWeaponTypeMine) &&
        !m_Explosion_FromSpitter)
        physicsImpulse();
}

void Effect_Explosion::physicsImpulse() {
    // 0x100407A0. One impulse per returned shape (no body deduplication or LOS ray).
#pragma clang fp contract(off)
    physics::Interface& phys = *g_physics_Interface;
    auto* params = phys.queryParamsNew();
    auto* sphere = phys.sphereNew();
    const Gear::Vec3 centre = object->posGet();

    sphere->set(&centre, radiusImpulse_);
    params->queryMaskSet(kQueryMaskImpulse, 0);
    sphere->commit();
    params->commit();
    auto* result = phys.overlapSphereWorld(kQueryContextCombat, phys.worldGet(0), sphere, kMaxOverlapShapes, params);
    phys.queriesRun(kQueryContextCombat);
    for (i32 i = 0; result && i < result->countGet(); ++i) {
        const auto* hit = result->hitGet(i);
        if (hit->bodyStaticGet()) continue;
        auto* body = hit->bodyGet();
        Gear::Vec3 bodyCentre;
        body->worldCenterOfMassGet(&bodyCentre);
        const Gear::Vec3 d = bodyCentre - centre;
        const f32 distance = std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);
        const f32 inverse = 1.0f / distance;  // The DLL has no zero-distance guard.
        const f32 ratio = distance / radiusImpulse_;
        f32 clamped = ratio;

        if (ratio < 0.0f) clamped = 0.0f;
        if (1.0f - ratio < 0.0f) clamped = 1.0f;
        const f32 y = inverse * d.y * m_ForceImpulsionMaximum;
        const f32 scale = 1.0f - clamped * kImpulseFalloff;
        const Gear::Vec3 impulse{scale * inverse * d.x * m_ForceImpulsionMaximum, scale * y,
                                 scale * inverse * d.z * m_ForceImpulsionMaximum};

        body->impulseApply(&impulse, true, true);
    }

    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(params);
    phys.sphereRelease(sphere);
}

void Effect_Explosion::state8Update(f32 dt) {
    // 0x1003EE70
#pragma clang fp contract(off)
    if (m_Explosion_ZoneEffect_Type == kZoneTypeExplosion) {
        pafPass();
    } else {
        if (m_Explosion_ZoneEffect_Type != kZoneTypeLasting) return;
        deployTime_ = dt + deployTime_;
        const f32 t = m_Explosion_SpeedDeployement * deployTime_;
        if (0.0f < m_Explosion_SpeedDeployement && zoneCurrent_ < radius_) {
            const f32 size = radius_ - t < 0.0f ? radius_ : t;
            zoneCurrent_ = size;
            const Gear::Vec3 zoneSize{size, size, size};
            if (zone_) g_AIFunctionTable->ZDE_SizeSet(zone_, &zoneSize);
        }

        if (m_ExploDuration_PersistantDuration.current < m_ExploDuration_PersistantDuration.duration) {
            if (!flareLayerEnabled_ && weaponType_ == kWeaponTypeFlare &&
                m_ExploDuration_PersistantDuration.duration * 0.5f <= m_ExploDuration_PersistantDuration.current) {
                // 0x1003EE70: enable layer 1 on material 0 once halfway through the flare's life.
                flareLayerEnabled_ = true;
                const ai::AIFunctionTable& ai = *g_AIFunctionTable;
                if (MDF* visual = ai.OBJ_MDFGet(object, kMdfVisual, 0))
                    if (i64 instance = ai.MATANIM_CreateInstanceAnim(visual, 0))
                        ai.MATANIM_SetInt(instance, kMaterialLayer1, kMaterialLayerEnable, 1);
            }

            pafPass();
            return;
        }
    }

    machine_.post(kEventEnd);
    m_ExploDuration_PersistantDuration.start = false;
    m_ExploDuration_TimerEachPaf.start = false;
    cooling_.clear();
}

void Effect_Explosion::state9Enter() {
    // 0x1003F220
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (weaponType_ != kWeaponTypeFlare) destroy();
    soundListStop(loop_);  // 0x1003A440 on +0x200
    for (OBJ* copy : copies_) {
        // Its first particle system's sub-systems stopped (MDF 10: 0x32 the count, 0x33 each,
        // 0x3D)
        if (MDF* particles = ai.OBJ_MDFGet(copy, kMdfParticles, 0)) {
            const i64 count = ai.MDF_Geti(particles, kParticleSubSystemCount, 0);
            for (i64 i = 0; i < count; i++)
                ai.MDF_Seti(particles, kParticleSubSystemStop, ai.MDF_Geti(particles, kParticleSubSystemId, i), 0);
        }

        if (GFX_LightAnim* light = instanceOf<GFX_LightAnim>(copy)) light->stop();  // 0x1013C600
    }

    copies_.clear();
}

void Effect_Explosion::state9Update(f32 dt) {
    // 0x1003EDF0
    if (weaponType_ == kWeaponTypeFlare && kFlareEndSeconds <= endTime_ && object) destroy();
    endTime_ = dt + endTime_;
}

void Effect_Explosion::groundSnap() {
    // 0x10040E50
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    struct Query {
        physics::Ray* ray;
        physics::QueryParams* params;
        physics::Result* result = nullptr;
    };

    std::vector<Query> queries(copies_.size() + 1);
    for (Query& query : queries) {
        query.params = phys.queryParamsNew();
        query.ray = phys.rayNew();
    }

    auto cast = [&](Query& query, OBJ* copy) {
        const Gear::Vec3 position = copy->posGet();
        const Gear::Vec3 from{position.x + kUp.x * kGroundProbeHeight, position.y + kUp.y * kGroundProbeHeight,
                              position.z + kUp.z * kGroundProbeHeight};
        const Gear::Vec3 delta{kUp.x * kGroundProbeDrop, kUp.y * kGroundProbeDrop, kUp.z * kGroundProbeDrop};

        query.ray->set(&from, &delta);
        query.params->queryMaskSet(kQueryMaskDefault & ~kQueryMaskDefaultOut, 0);  // the default without 0x6000
        query.ray->commit();
        query.params->commit();
        query.result = phys.castRayWorld(kQueryContextProbes, phys.worldGet(0), query.ray, kProbeMaxHits, query.params);
    };

    // Query 0 is the base effect's copy, query i + 1 the persistent copy i
    if (sfxCopy_) cast(queries[0], sfxCopy_);
    for (size_t i = 0; i < copies_.size(); i++) cast(queries[i + 1], copies_[i]);
    phys.queriesRun(kQueryContextProbes);
    for (size_t i = 0; i < queries.size(); i++) {
        if (!queries[i].result || queries[i].result->countGet() == 0) continue;
        const physics::CastHit* hit = queries[i].result->hitGet(0);
        if (!hit->bodyStaticGet()) continue;
        OBJ* copy = i == 0 ? sfxCopy_ : copies_[i - 1];
        if (!copy) continue;
        const Gear::Vec3 sight = copy->sightGet();
        if (i == 0 && onWater_) {
            ai.OBJ_BankingSet(copy, &kUp, &sight);
            continue;
        }

        copy->posSet(&hit->position);  // vt+0x1C
        ai.OBJ_BankingSet(copy, &hit->normal, &sight);  // vt+0x38(the hit's normal, its sight)
    }

    // 0x1003EC90(3)
    for (size_t i = queries.size(); i-- > 0;) {
        if (queries[i].result) phys.resultRelease(queries[i].result);
        phys.queryParamsRelease(queries[i].params);
        phys.rayRelease(queries[i].ray);
    }
}

// The giant of the file with state8Enter (106 lines, under the cut limit): left whole, the paragraphs are its steps:
// the objects in the zone minus the cooling ones, the sight test, the pafs, the shake queue.
void Effect_Explosion::pafPass() {
    // 0x10041610
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    u32 type = kPafTypeExplosion;  // (kept from one object to the next)

    ai.SCR_AddFilter(kOverlapFilterA, kOverlapFilterAClass, 0, 0, 0);
    ai.SCR_AddFilter(kOverlapFilterB, kOverlapFilterBClass, 0, 0, 0);
    OBJ* objects[kMaxOverlapObjects] = {};
    const i64 count = zone_ ? ai.ZDE_OverlapSnPBvBvGetAllObj(zone_, objects, kMaxOverlapObjects) : 0;
    const GMatManager* materials = GMatManager::instance();

    for (i64 i = 0; i < count; i++) {
        for (const Cooling& cooldown : cooling_) {
            if (objects[i] && cooldown.object == objects[i]) objects[i] = nullptr;
        }

        if (!objects[i]) continue;

        // In sight: from 0.5 m above the zone to its centre (its position + 0.1 up without one)
        const Gear::Vec3 position = objects[i]->posGet();
        Gear::Vec3 from = object->posGet();
        Gear::Vec3 boundsCentre{};

        ai.OBJ_BVCenterGet(objects[i], &boundsCentre);
        Gear::Vec3 to = position;
        if (boundsCentre.x == 0.0f && boundsCentre.y == 0.0f &&
            boundsCentre.z == 0.0f)  // (every bit but the signs clear)
            to.z = to.z + kSightLiftWithoutBounds;
        else
            to = {boundsCentre.x + position.x, boundsCentre.y + position.y, boundsCentre.z + position.z};
        from.z = from.z + kSightLift;
        physics::QueryParams* params = phys.queryParamsNew();
        physics::Ray* ray = phys.rayNew();
        const Gear::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};

        ray->set(&from, &delta);
        params->queryMaskSet(kQueryMaskSight, 0);
        params->ignoreObject(objects[i]);
        ray->commit();
        params->commit();
        physics::Result* result = phys.castRayWorld(kQueryContextCombat, phys.worldGet(0), ray, kSightMaxHits, params);
        phys.queriesRun(kQueryContextCombat);
        for (i32 k = 0; objects[i] && result && k < result->countGet(); k++) {
            const physics::CastHit* hit = result->hitGet(k);
            if (hit->bodyStaticGet() || hit->bodyKeyframedGet()) {
                const f32 coefficient =
                    // 0x102A9020
                    materials ? materials->penetratingCoef(hit->gameMaterialGet()) : kNoMaterialPenetration;

                if (0.0f < coefficient) objects[i] = nullptr;
            }
        }

        if (result) phys.resultRelease(result);
        phys.queryParamsRelease(params);
        phys.rayRelease(ray);
    }

    const Gear::Vec3 direction = object->bankingGet();  // vt+0x34: the paf's direction
    for (i64 i = 0; i < count; i++) {
        OBJ* hitObject = objects[i];
        if (!hitObject) continue;
        MDF* target = ai.OBJ_MdfByRankGet(hitObject, 0);

        // A player's puppet (0x10140E70: its actor's type 0x15)
        const Puppet* puppet = instanceOf<Puppet>(hitObject);
        const bool isPlayer = puppet && puppet->entity() && puppet->entity()->type() == kEntityTypePlayer;
        const Gear::Vec3 position = hitObject->posGet();
        const Gear::Vec3 zonePosition = object->posGet();
        const f32 horizontalDistance = std::sqrt((zonePosition.y - position.y) * (zonePosition.y - position.y) +
                                                 (zonePosition.x - position.x) * (zonePosition.x - position.x));
        f32 damage = curveWithin(isPlayer ? m_Zone_DamageByDistancePC : m_Zone_DamageByDistance, horizontalDistance);

        // (the game flags' RTS bit 6 and a turret's curve: [I] not taken, no RTS mode)
        if (m_Explosion_FromSpitter) {
            type = kPafTypeSpitter;
        } else if (m_Explosion_FromGPE || weaponType_ == kWeaponTypeMolotov) {
            type = shakePending_ ? kPafTypeGpeFirstPass : kPafTypeFire;
        } else if (weaponType_ == kWeaponTypeGrenade) {
            type = kPafTypeGrenade;
        } else if (weaponType_ == kWeaponTypeMine) {
            type = kPafTypeExplosion;
        }

        f32 damageToSend = damage;
        effectsApply(&type, &damageToSend);  // 0x1003B9E0
        // (ours, co-op: a guest's copy of the host's explosion hurts nothing, coop.md 12.23: the host's pafs reach its player as its body's)
        if (0.0f < damage && !CoopLink::guest()) {  // (the curve's damage, before the bonuses)
            pafMessageSend(target, type, direction, damageToSend, 0.0f, owner_, zonePosition, weaponType_, 0, 0,
                           DamageInfoBodyPart{}, nullptr);
            cooling_.push_back({hitObject, 0.0f});
        }
    }

    // 0x10041610 / 0x102DB610: valid players, smallest radius containing the actor (3D).
    if (shakePending_ && !m_ShakeCams.empty()) {
        PlayerManager* players = PlayerManager::instance();
        for (i32 i = 0; players && i < kMaxPlayers; ++i) {
            Player* slot = players->slot(i);
            if (!slot || slot->state != 0 || !slot->actor) continue;
            PlayableActor* actor = slot->actor;
            const Gear::Vec3 toActor = actor->object->posGet() - object->posGet();
            const f32 distanceSquared = toActor.y * toActor.y + toActor.x * toActor.x + toActor.z * toActor.z;
            const ShakeCam* smallest = nullptr;

            for (const ShakeCam& entry : m_ShakeCams) {
                if (distanceSquared <= entry.radius * entry.radius && (!smallest || entry.radius < smallest->radius))
                    smallest = &entry;
            }

            if (smallest) actor->shakeAdd(smallest->action, kShakeChannel, -2.0f, true);
        }
    }

    shakePending_ = false;
}

void Effect_Explosion::stateGet(ExplosionState* out) const {
    out->state = machine_.leaf();
    out->weaponType = weaponType_;
    out->wait = waitTime_;
    out->waitElapsed = waitElapsed_;
    OBJ* falling = falling_ ? g_AIFunctionTable->SCR_ObjRefResolve(falling_) : nullptr;
    out->falling = falling != nullptr;
    out->fallingPosition = falling ? falling->posGet() : Gear::Vec3{};
    out->zoneSize = zoneCurrent_;
    out->life = m_ExploDuration_PersistantDuration.current;
    out->copies = i32(copies_.size());
}

void Effect_Explosion::state7Enter() {
    // 0x1003FE70: glass breaks at impact; the burning liquid falls to the floor
    // before state 8 deploys the lasting zone. The wait is seconds per metre.
#pragma clang fp contract(off)
    const auto& ai = *g_AIFunctionTable;
    if (weaponType_ == kWeaponTypeMolotov) {
        fallTo_ = fallDelta_ = {};
        Gear::Vec3 direction = offset_;
        const f32 length = std::sqrt(direction.y * direction.y + direction.x * direction.x + direction.z * direction.z);
        if (direction.x != 0.0f || direction.y != 0.0f || direction.z != 0.0f) direction = direction * (1.0f / length);
        const Gear::Vec3 position = object->posGet() + direction * kMolotovSetBack;
        object->posSet(&position);
        fallFrom_ = position;
        if (PlayerManager* players = PlayerManager::instance())
            if (Player* player = players->slot(0); player && player->actor) {
                const Gear::Vec3 toPlayer = player->actor->object->posGet() - position;
                sounds_.play(oneShots_,
                             toPlayer.y * toPlayer.y + toPlayer.x * toPlayer.x + toPlayer.z * toPlayer.z <=
                                     kCloseSoundDistanceSquared
                                 ? kSoundItemMolotovClose
                                 : kSoundItemMolotovFar,
                             object, 0, false, i64(kSoundFlagsAll), -1, -1, 0);
            }
        if (!(std::fabs(offset_.x) > 1e-7f || std::fabs(offset_.y) > 1e-7f || std::fabs(offset_.z) > 1e-7f))
            direction = object->sightGet();
        auto spawn = [&](u32 key) -> OBJRef* {
            OBJ* model = key ? g_ai_EngineInterface->objectGet(key) : nullptr;
            OBJ* copy = model ? ai.OBJ_DuplicatePosSet(model, &position) : nullptr;
            if (!copy) return nullptr;
            ai.OBJ_ControlRenderSet(copy, 1);
            ai.OBJ_ControlApplySet(copy, 1);

            return ai.OBJ_ObjRefGet(copy);
        };

        falling_ = spawn(m_VFX_Falling);
        glass_ = spawn(m_VFX_ExploGlasse);
        auto& phys = *g_physics_Interface;
        struct Query {
            physics::Ray* ray;
            physics::QueryParams* params;
            physics::Result* result;
        } queries[2];

        // The wall ray (0) goes back along the offset, the floor ray (1) goes down
        const Gear::Vec3 from[2] = {position + direction * kMolotovWallRayStart,
                                    position + Gear::Vec3{0, 0, kMolotovFloorRayLift}};
        const Gear::Vec3 delta[2] = {(direction * kMolotovWallRayExtra + direction) * -1.0f,
                                     {0, 0, kMolotovFloorRayDrop}};

        for (int i = 0; i < 2; ++i) {
            queries[i].ray = phys.rayNew();
            queries[i].params = phys.queryParamsNew();
            queries[i].ray->set(&from[i], &delta[i]);
            queries[i].params->queryMaskSet(kQueryMaskDefault & ~kQueryMaskDefaultOut, 0);
            queries[i].ray->commit();
            queries[i].params->commit();
            queries[i].result = phys.castRayWorld(kQueryContextProbes, phys.worldGet(0), queries[i].ray, kProbeMaxHits,
                                                  queries[i].params);
        }

        phys.queriesRun(kQueryContextProbes);
        const physics::CastHit* wall =
            queries[0].result && queries[0].result->countGet() ? queries[0].result->hitGet(0) : nullptr;
        const Gear::Vec3 sight = wall ? wall->normal : direction * -1.0f;

        if (OBJ* falling = ai.SCR_ObjRefResolve(falling_)) {
            Gear::Vec3 banking = falling->bankingGet();
            falling->sightBankingSet(&sight, &banking);
            banking = falling->bankingGet();
            if (OBJ* glass = ai.SCR_ObjRefResolve(glass_)) glass->sightBankingSet(&sight, &banking);
        }

        const physics::CastHit* floor =
            queries[1].result && queries[1].result->countGet() ? queries[1].result->hitGet(0) : nullptr;
        fallTo_ = floor ? floor->position : position;
        fallDelta_ = fallFrom_ - fallTo_;
        for (auto& query : queries) {
            if (query.result) phys.resultRelease(query.result);
            phys.rayRelease(query.ray);
            phys.queryParamsRelease(query.params);
        }
    }

    waitElapsed_ = 0;
    waitTime_ *= std::sqrt(fallDelta_.x * fallDelta_.x + fallDelta_.y * fallDelta_.y + fallDelta_.z * fallDelta_.z);
}

void Effect_Explosion::state7Update(f32 dt) {
    // 0x1003F000 / 0x10042BF0. Completion uses the falling copy's last position,
    // not an extra snap to the destination; the original advances the clock last.
#pragma clang fp contract(off)
    const auto& ai = *g_AIFunctionTable;
    OBJ* falling = ai.SCR_ObjRefResolve(falling_);
    if (waitElapsed_ < waitTime_) {
        if (falling && waitTime_ > 0 &&
            (std::fabs(fallDelta_.x) > 1e-7f || std::fabs(fallDelta_.y) > 1e-7f || std::fabs(fallDelta_.z) > 1e-7f)) {
            const f32 t = std::clamp(waitElapsed_ / waitTime_, 0.0f, 1.0f);
            const Gear::Vec3 position = (fallTo_ - fallFrom_) * t + fallFrom_;
            falling->posSet(&position);
        }
    } else {
        waiting_ = false;
        if (falling) {
            const Gear::Vec3 position = falling->posGet();
            object->posSet(&position);
            if (auto* particles = instanceOf<SFX_ParticuleAutoDestroy>(falling))
                particles->canBeDestroyedSet(true, true);
            else
                ai.OBJ_DestroyRequest(falling);
            fallTo_ = fallFrom_ = {};
        }

        machine_.post(kEventDeploy);
    }

    waitElapsed_ += dt;
}

bool Effect_Explosion::coopReplay(u32 model, const Gear::Mat4& matrix, const Gear::Vec3& offset, const Gear::Vec3& at,
                                  const Gear::Vec3& normal, i32 weaponType) {
    // Ours (co-op): the host's explosion on a guest, made as the sites make theirs (a copy of the model at the matrix, applied with the
    // record's point and normal and the weapon type, started), with no owner and no projectile
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* source = model ? g_ai_EngineInterface->objectGet(model) : nullptr;
    OBJ* copy = source ? ai.OBJ_Duplicate(source) : nullptr;
    if (!copy) return false;

    copy->matrixSetM44(&matrix);
    auto* effect = instanceOf<Effect_Explosion>(copy);
    if (!effect) {
        ai.OBJ_DestroyRequest(copy);
        return false;
    }

    WeaponPafRecord record;
    record.position = at;
    record.normal = normal;
    effect->apply(offset, record, true, nullptr, weaponType, nullptr, 0, true);
    effect->effectStart();
    return true;
}

}  // namespace Rabbids
