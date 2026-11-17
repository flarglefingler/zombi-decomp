#include "Rabbids/Weapons/Projectiles/Effect_Explosion.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Managers/gmat_manager.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Audio/SoundManager.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Effects/SFX_ParticuleAutoDestroy.h"
#include "Rabbids/Effects/GFX_LightAnim.h"

// Effect_Explosion (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   effect_explosion.cpp                          (no class of its own)
//   effect_explosion_molotov.cpp                  (no class of its own)

namespace Rabbids {

namespace {

constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

bool nonZero(Gear::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }

Gear::Vec3 unit(Gear::Vec3 v) {
    const f32 inv = 1.0f / std::sqrt(v.y * v.y + v.x * v.x + v.z * v.z);
    return {inv * v.x, inv * v.y, inv * v.z};
}

// The player 0's actor (0x102DBCF0(0): the player slot's +0x44)
PlayableActor* player0() {
    PlayerManager* pm = PlayerManager::instance();
    Player* p = pm ? pm->slot(0) : nullptr;
    return p ? p->actor : nullptr;
}

// A curve's value at x within its reach (MTH_FloatCurveMaxXGet), 0 past it or without one
f32 curveWithin(MathCurve* c, f32 x) {
    if (!c) return 0.0f;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (ai.MTH_FloatCurveMaxXGet(c) < x) return 0.0f;
    return ai.MTH_FloatCurve(c, x);  // 0x10011490
}

}  // namespace

Effect_Explosion::Effect_Explosion(const reflx::View& values)
    : Effect_Zone(values.base("rabbids::Effect_Zone"), kClassName) {
    // 0x1003E600 (the paf's type +0x68 = 0x1000), the fields 0x10042610 registers.
    pafType_ = 0x1000;
    Tuning t(values, kClassName);
    m_VFX_Falling = t.key("m_VFX_Falling");
    m_VFX_ExploGlasse = t.key("m_VFX_ExploGlasse");
    m_Explosion_WaitBeforeExplode = t.f("m_Explosion_WaitBeforeExplode");
    m_Explosion_FromGPE = t.b("m_Explosion_FromGPE");
    m_Explosion_FromSpitter = t.b("m_Explosion_FromSpitter");
    m_Explosion_FromExposiveZombie = t.b("m_Explosion_FromExposiveZombie");
    m_GenerateAoEPhysic = t.i("m_GenerateAoEPhysic");
    m_ForceImpulsionMaximum = t.f("m_ForceImpulsionMaximum");
    m_RadiusImpulsionMax = t.f("m_RadiusImpulsionMax");
    m_Explosion_Detection = t.i("m_Explosion_Detection");
    m_Explosion_ZoneEffect_Type = t.i("m_Explosion_ZoneEffect_Type");
    m_Explosion_SpeedDeployement = t.f("m_Explosion_SpeedDeployement");
    auto timer = [&](const char* name) {
        Timer r;
        Tuning s(values.structField(name), "rabbids::EffectZone_Timer");
        r.duration = s.f("m_EffectZone_Duration");
        r.start = s.b("m_EffectZone_Start");
        r.current = s.f("m_EffectZone_CurrentTimer");

        return r;
    };

    for (size_t i = 0, n = values.arraySize("m_ShakeCams"); i < n; ++i) {
        Tuning entry(values.element("m_ShakeCams", i), "Effect_Explosion.m_ShakeCams");
        m_ShakeCams.push_back({entry.f("m_radius"), entry.i("m_shake")});
    }

    m_ExploDuration_PersistantDuration = timer("m_ExploDuration_PersistantDuration");
    m_ExploDuration_TimerEachPaf = timer("m_ExploDuration_TimerEachPaf");
    for (size_t i = 0, n = values.arraySize("m_ListSfxZonePersistante"); i < n; i++) {
        Tuning e(values.element("m_ListSfxZonePersistante", i), "rabbids::SfxZonePersistante");
        m_ListSfxZonePersistante.push_back({e.v("m_Offset"), e.b("m_OrientionZObject"), e.key("m_Sfx")});
    }
}

void Effect_Explosion::reset() {
    // 0x100423A0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Effect_Zone::reset();  // 0x1003D9D0

    // (+0x264's reference released)
    matAnim_ = false;    // +0x238
    cooling_.clear();    // +0x19C
    copies_.clear();     // +0x22C
    wait_ = waitElapsed_ = 0.0f;  // +0x214 / +0x21C
    waiting_ = false;    // +0x218

    // (+0x224's reference released)
    zoneCurrent_ = 0.0f;  // +0x240
    radius_ = 1.0f;       // +0x248
    shakePending_ = true;  // +0x255
    sounds_.init(object);           // 0x10039B30
    oneShots_ = {{-1}, -1};         // +0x1EC, 0x10039B10: untracked

    // R: the larger reach of the player's curve and the zombies'
    const f32 pcMax = m_Zone_DamageByDistancePC ? ai.MTH_FloatCurveMaxXGet(m_Zone_DamageByDistancePC) : 0.0f;
    f32 r = m_Zone_DamageByDistance ? ai.MTH_FloatCurveMaxXGet(m_Zone_DamageByDistance) : 0.0f;
    if (r <= pcMax) r = pcMax;
    radius_ = r;
    radiusImpulse_ = m_RadiusImpulsionMax == -1.0f ? r * 0.5f * 2.5f : m_RadiusImpulsionMax;  // +0x24C

    // The zone's size: R for an explosion, 0.1 otherwise
    const Gear::Vec3 size = m_Explosion_ZoneEffect_Type == 1 ? Gear::Vec3{r, r, r} : Gear::Vec3{0.1f, 0.1f, 0.1f};
    if (zone_) ai.ZDE_SizeSet(zone_, &size);
}

void Effect_Explosion::effectStart() {
    // 0x100414A0
    wait_ = m_Explosion_WaitBeforeExplode;
    if (0.0f < wait_) {
        waiting_ = true;
        machine_.post(6);
    } else {
        waiting_ = false;
        machine_.post(7);
    }
}

void Effect_Explosion::finish() {
    // 0x10043320
    machine_.post(8);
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
    if (onWater_ && weaponType_ != 0x52 && weaponType_ != 0x55 && sfxCopy_) {
        const Gear::Vec3 p{waterSurface_.x + kUp.x * 0.025f, waterSurface_.y + kUp.y * 0.025f,
                           waterSurface_.z + kUp.z * 0.025f};
        sfxCopy_->posSet(&p);  // vt+0x1C
    }
}

void Effect_Explosion::waterTest() {
    // 0x10040A00
#pragma clang fp contract(off)
    onWater_ = false;      // +0x254
    waterSurface_ = {};    // +0x258
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* projectile = ai.SCR_ObjRefResolve(projectile_);  // +0x6C
    if (weaponType_ == 0x52 || weaponType_ == 0x55) return;
    physics::Interface& phys = *g_physics_Interface;
    struct Query {
        physics::Ray* ray;
        physics::QueryParams* params;
        physics::Result* result = nullptr;
    };

    Query q[2];
    for (Query& x : q) {
        x.params = phys.queryParamsNew();
        x.ray = phys.rayNew();
    }

    const Gear::Vec3 p = object->posGet();

    // From 15 m above down 30 m, the water mask 0x40000
    {
        const Gear::Vec3 from{kUp.x * 15.0f + p.x, p.y + kUp.y * 15.0f, p.z + kUp.z * 15.0f};
        const Gear::Vec3 delta{kUp.x * -30.0f, kUp.y * -30.0f, kUp.z * -30.0f};
        q[0].ray->set(&from, &delta);
        if (projectile) q[0].params->ignoreObject(projectile);
        q[0].params->queryMaskSet(0x40000, 0);
        q[0].ray->commit();
        q[0].params->commit();
        q[0].result = phys.castRayWorld(2, phys.worldGet(0), q[0].ray, 1, q[0].params);
    }

    // From 0.25 m above down 0.5 m, mask 1
    {
        const Gear::Vec3 from{kUp.x * 0.25f + p.x, p.y + kUp.y * 0.25f, p.z + kUp.z * 0.25f};
        const Gear::Vec3 delta{kUp.x * -0.5f, kUp.y * -0.5f, kUp.z * -0.5f};
        q[1].ray->set(&from, &delta);
        if (projectile) q[1].params->ignoreObject(projectile);
        q[1].params->queryMaskSet(1, 0);
        q[1].ray->commit();
        q[1].params->commit();
        q[1].result = phys.castRayWorld(2, phys.worldGet(0), q[1].ray, 1, q[1].params);
    }

    phys.queriesRun(2);
    if (q[0].result && q[0].result->countGet() != 0) {
        const physics::CastHit* water = q[0].result->hitGet(0);
        const u32 m = water->materialGet();  // vt+0xC
        if (m == 0x14 || m == 0x12 || m == 0x13) {
            bool under = false;
            if (q[1].result && q[1].result->countGet() != 0)
                under = q[1].result->hitGet(0)->position.z > water->position.z;
            if (!under) {
                onWater_ = true;
                waterSurface_ = water->position;

                // The base effect: a water splash (+0x30)
                m_EffectBase_SFX_Template = m == 0x14 ? 0x4B9000ACu : 0x4BD038BCu;
            }
        }
    }

    // 0x1003EC90(3): released, last to first
    for (int i = 1; i >= 0; i--) {
        if (q[i].result) phys.resultRelease(q[i].result);
        phys.queryParamsRelease(q[i].params);
        phys.rayRelease(q[i].ray);
    }
}

void Effect_Explosion::state8Enter() {
    // 0x1003F3A0
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    matAnim_ = false;   // +0x238
    endTime_ = 0.0f;    // +0x23C
    shakePending_ = true;

    // The base effect's projector: along −(its Z + the offset's direction), or −Z
    auto projectorDir = [&](OBJ* copy) {
        Gear::Vec3 d;
        if (nonZero(offset_)) {
            offset_ = unit(offset_);  // (kept: +0xD4)
            const Gear::Vec3 z = copy->bankingGet();
            d = {offset_.x + z.x, z.y + offset_.y, z.z + offset_.z};
            if (nonZero(d)) d = unit(d);
        } else {
            d = copy->bankingGet();
        }

        return Gear::Vec3{d.x * -1.0f, d.y * -1.0f, d.z * -1.0f};
    };

    if (sfxCopy_) {
        const Gear::Vec3 d = projectorDir(sfxCopy_);
        if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(sfxCopy_)) fx->directionSet(d);
        if (GFX_LightAnim* light = instanceOf<GFX_LightAnim>(sfxCopy_)) light->directionSet(d);  // 0x1003E4C0
    }

    if (zone_) zoneCurrent_ = ai.ZDE_SizeGet(zone_);  // +0x240
    deployTime_ = 0.0f;                              // +0x250
    waiting_ = false;                                // +0x218
    PlayableActor* player = player0();
    const Gear::Vec3 zp = object->posGet();
    const Gear::Vec3 pp = player && player->object ? player->object->posGet() : Gear::Vec3{};
    const Gear::Vec3 d{zp.x - pp.x, zp.y - pp.y, zp.z - pp.z};

    if (m_Explosion_ZoneEffect_Type == 2) {
        // The loop (item 5), the timers, the persistent effects
        sounds_.play(loop_, 5, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
        m_ExploDuration_TimerEachPaf.current = m_ExploDuration_TimerEachPaf.duration;  // +0x174 = +0x16C
        m_ExploDuration_PersistantDuration.start = true;
        m_ExploDuration_PersistantDuration.current = 0.0f;
        m_ExploDuration_TimerEachPaf.start = true;
        for (const Persistant& e : m_ListSfxZonePersistante) {
            OBJ* tpl = e.sfx ? g_ai_EngineInterface->objectGet(e.sfx) : nullptr;
            if (!tpl) continue;
            OBJ* copy;
            if (!e.oriented) {
                const Gear::Vec3 p{e.offset.x + zp.x, zp.y + e.offset.y, zp.z + e.offset.z};
                copy = ai.OBJ_DuplicatePosSet(tpl, &p);
            } else {
                copy = ai.OBJ_DuplicatePosSet(tpl, &zp);

                // Its Z the zone's banking, Y its sight (vt+0x38: 0xB63390, as OBJ_BankingSet)
                const Gear::Vec3 banking = object->bankingGet(), sight = object->sightGet();
                ai.OBJ_BankingSet(copy, &banking, &sight);

                // Then moved along its Z by the offset's z
                const f32 k = e.offset.z;
                const Gear::Vec3 z = copy->bankingGet();
                const f32 zx = k * z.x, zz = z.z * k, zy = z.y * k;
                const Gear::Vec3 cp = copy->posGet();
                const Gear::Vec3 np{zx + cp.x, cp.y + zy, cp.z + zz};

                copy->posSet(&np);
            }

            ai.OBJ_ControlApplySet(copy, 1);
            ai.OBJ_ControlRenderSet(copy, 1);
            const Gear::Vec3 dir = projectorDir(copy);
            if (SFX_ParticuleAutoDestroy* fx = instanceOf<SFX_ParticuleAutoDestroy>(copy)) fx->directionSet(dir);
            if (GFX_LightAnim* light = instanceOf<GFX_LightAnim>(copy)) {
                light->directionSet(dir);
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

    const f32 dist2 = d.y * d.y + d.x * d.x + d.z * d.z;
    if (!onWater_ || m_Explosion_FromGPE) {
        sounds_.play(oneShots_, dist2 <= 81.0f ? 3 : 4, object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
    } else {
        if (AIManager* manager = AIManager::instance())
            if (SoundManager* sound = manager->sound()) sound->explosionWater(object);
    }

    // The player within R and its health above the player's curve there: item 6 on the player
    if (dist2 < radius_ * radius_ && player) {
        const f32 dist = std::sqrt(dist2);
        const f32 dmg = curveWithin(m_Zone_DamageByDistancePC, dist);
        if (0.0f < player->health() - dmg)
            sounds_.play(oneShots_, 6, player->object, 0, false, i64(0xFFFFFFFFu), -1, -1, 0);
    }

    // 0x1003F3A0: the exploding zombie's weapon type is -1, so it does not enter this path.
    if (m_GenerateAoEPhysic && (m_Explosion_FromGPE || weaponType_ == 0x51 || weaponType_ == 0x12F) &&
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
    params->queryMaskSet(0x110800, 0);
    sphere->commit();
    params->commit();
    auto* result = phys.overlapSphereWorld(0, phys.worldGet(0), sphere, 16, params);
    phys.queriesRun(0);
    for (i32 i = 0; result && i < result->countGet(); ++i) {
        const auto* hit = result->hitGet(i);
        if (hit->bodyStaticGet()) continue;
        auto* body = hit->bodyGet();
        Gear::Vec3 p;
        body->worldCenterOfMassGet(&p);
        const Gear::Vec3 d = p - centre;
        const f32 distance = std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);
        const f32 inverse = 1.0f / distance;  // The DLL has no zero-distance guard.
        const f32 ratio = distance / radiusImpulse_;
        f32 clamped = ratio;

        if (ratio < 0.0f) clamped = 0.0f;
        if (1.0f - ratio < 0.0f) clamped = 1.0f;
        const f32 y = inverse * d.y * m_ForceImpulsionMaximum;
        const f32 scale = 1.0f - clamped * 0.3f;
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
    if (m_Explosion_ZoneEffect_Type == 1) {
        pafPass();
    } else {
        if (m_Explosion_ZoneEffect_Type != 2) return;
        deployTime_ = dt + deployTime_;
        const f32 t = m_Explosion_SpeedDeployement * deployTime_;
        if (0.0f < m_Explosion_SpeedDeployement && zoneCurrent_ < radius_) {
            const f32 s = radius_ - t < 0.0f ? radius_ : t;
            zoneCurrent_ = s;
            const Gear::Vec3 size{s, s, s};
            if (zone_) g_AIFunctionTable->ZDE_SizeSet(zone_, &size);
        }

        if (m_ExploDuration_PersistantDuration.current < m_ExploDuration_PersistantDuration.duration) {
            if (!matAnim_ && weaponType_ == 0x55 &&
                m_ExploDuration_PersistantDuration.duration * 0.5f <= m_ExploDuration_PersistantDuration.current) {
                // 0x1003EE70: enable layer 1 on material 0 once halfway through the flare's life.
                matAnim_ = true;
                const ai::AIFunctionTable& ai = *g_AIFunctionTable;
                if (MDF* visual = ai.OBJ_MDFGet(object, 3, 0))
                    if (i64 instance = ai.MATANIM_CreateInstanceAnim(visual, 0))
                        ai.MATANIM_SetInt(instance, 1, 0x10000001, 1);
            }

            pafPass();
            return;
        }
    }

    machine_.post(8);
    m_ExploDuration_PersistantDuration.start = false;
    m_ExploDuration_TimerEachPaf.start = false;
    cooling_.clear();
}

void Effect_Explosion::state9Enter() {
    // 0x1003F220
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (weaponType_ != 0x55) destroy();
    soundListStop(loop_);  // 0x1003A440 on +0x200
    for (OBJ* copy : copies_) {
        // Its first particle system's sub-systems stopped (MDF 10: 0x32 the count, 0x33 each,
        // 0x3D)
        if (MDF* par = ai.OBJ_MDFGet(copy, 10, 0)) {
            const i64 n = ai.MDF_Geti(par, 0x32, 0);
            for (i64 i = 0; i < n; i++) ai.MDF_Seti(par, 0x3D, ai.MDF_Geti(par, 0x33, i), 0);
        }

        if (GFX_LightAnim* light = instanceOf<GFX_LightAnim>(copy)) light->stop();  // 0x1013C600
    }

    copies_.clear();
}

void Effect_Explosion::state9Update(f32 dt) {
    // 0x1003EDF0
    if (weaponType_ == 0x55 && 60.0f <= endTime_ && object) destroy();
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

    std::vector<Query> q(copies_.size() + 1);
    for (Query& x : q) {
        x.params = phys.queryParamsNew();
        x.ray = phys.rayNew();
    }

    auto cast = [&](Query& x, OBJ* o) {
        const Gear::Vec3 p = o->posGet();
        const Gear::Vec3 from{p.x + kUp.x * 0.1f, p.y + kUp.y * 0.1f, p.z + kUp.z * 0.1f};
        const Gear::Vec3 delta{kUp.x * -5.0f, kUp.y * -5.0f, kUp.z * -5.0f};

        x.ray->set(&from, &delta);
        x.params->queryMaskSet(0x52801u & 0xFFFF9FFFu, 0);  // the default without 0x6000
        x.ray->commit();
        x.params->commit();
        x.result = phys.castRayWorld(2, phys.worldGet(0), x.ray, 1, x.params);
    };

    if (sfxCopy_) cast(q[0], sfxCopy_);
    for (size_t i = 0; i < copies_.size(); i++) cast(q[i + 1], copies_[i]);
    phys.queriesRun(2);
    for (size_t i = 0; i < q.size(); i++) {
        if (!q[i].result || q[i].result->countGet() == 0) continue;
        const physics::CastHit* h = q[i].result->hitGet(0);
        if (!h->bodyStaticGet()) continue;
        OBJ* o = i == 0 ? sfxCopy_ : copies_[i - 1];
        if (!o) continue;
        const Gear::Vec3 sight = o->sightGet();
        if (i == 0 && onWater_) {
            ai.OBJ_BankingSet(o, &kUp, &sight);
            continue;
        }

        o->posSet(&h->position);              // vt+0x1C
        ai.OBJ_BankingSet(o, &h->normal, &sight);  // vt+0x38(the hit's normal, its sight)
    }

    // 0x1003EC90(3)
    for (size_t i = q.size(); i-- > 0;) {
        if (q[i].result) phys.resultRelease(q[i].result);
        phys.queryParamsRelease(q[i].params);
        phys.rayRelease(q[i].ray);
    }
}

void Effect_Explosion::pafPass() {
    // 0x10041610
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    physics::Interface& phys = *g_physics_Interface;
    u32 type = 0x1002;  // (kept from one object to the next)

    ai.SCR_AddFilter(0x10001, 0x13, 0, 0, 0);
    ai.SCR_AddFilter(0x90001, 0xD, 0, 0, 0);
    OBJ* objs[16] = {};
    const i64 n = zone_ ? ai.ZDE_OverlapSnPBvBvGetAllObj(zone_, objs, 16) : 0;
    const GMatManager* gm = GMatManager::instance();

    for (i64 i = 0; i < n; i++) {
        for (const Cooling& c : cooling_)
            if (objs[i] && c.object == objs[i]) objs[i] = nullptr;
        if (!objs[i]) continue;

        // In sight: from 0.5 m above the zone to its centre (its position + 0.1 up without one)
        const Gear::Vec3 p = objs[i]->posGet();
        Gear::Vec3 from = object->posGet();
        Gear::Vec3 c{};

        ai.OBJ_BVCenterGet(objs[i], &c);
        Gear::Vec3 to = p;
        if (c.x == 0.0f && c.y == 0.0f && c.z == 0.0f)  // (every bit but the signs clear)
            to.z = to.z + 0.1f;
        else
            to = {c.x + p.x, c.y + p.y, c.z + p.z};
        from.z = from.z + 0.5f;
        physics::QueryParams* q = phys.queryParamsNew();
        physics::Ray* r = phys.rayNew();
        const Gear::Vec3 delta{to.x - from.x, to.y - from.y, to.z - from.z};

        r->set(&from, &delta);
        q->queryMaskSet(0x801, 0);
        q->ignoreObject(objs[i]);
        r->commit();
        q->commit();
        physics::Result* res = phys.castRayWorld(0, phys.worldGet(0), r, 4, q);
        phys.queriesRun(0);
        for (i32 k = 0; objs[i] && res && k < res->countGet(); k++) {
            const physics::CastHit* h = res->hitGet(k);
            if (h->bodyStaticGet() || h->bodyKeyframedGet()) {
                const f32 coef = gm ? gm->penetratingCoef(h->gameMaterialGet()) : 100.0f;  // 0x102A9020
                if (0.0f < coef) objs[i] = nullptr;
            }
        }

        if (res) phys.resultRelease(res);
        phys.queryParamsRelease(q);
        phys.rayRelease(r);
    }

    const Gear::Vec3 dir = object->bankingGet();  // vt+0x34: the paf's direction
    for (i64 i = 0; i < n; i++) {
        OBJ* o = objs[i];
        if (!o) continue;
        MDF* target = ai.OBJ_MdfByRankGet(o, 0);

        // A player's puppet (0x10140E70: its actor's type 0x15)
        const Puppet* pup = instanceOf<Puppet>(o);
        const bool isPlayer = pup && pup->entity() && pup->entity()->type() == 0x15;
        const Gear::Vec3 p = o->posGet();
        const Gear::Vec3 zp = object->posGet();
        const f32 hd = std::sqrt((zp.y - p.y) * (zp.y - p.y) + (zp.x - p.x) * (zp.x - p.x));
        f32 dmg = curveWithin(isPlayer ? m_Zone_DamageByDistancePC : m_Zone_DamageByDistance, hd);

        // (the game flags' RTS bit 6 and a turret's curve: [I] not taken, no RTS mode)
        if (m_Explosion_FromSpitter) {
            type = 0x10002;
        } else if (m_Explosion_FromGPE || weaponType_ == 0x52) {
            type = shakePending_ ? 0x1004 : 0x200;
        } else if (weaponType_ == 0x51) {
            type = 0x1001;
        } else if (weaponType_ == 0x12F) {
            type = 0x1002;
        }

        f32 sent = dmg;
        effectsApply(&type, &sent);  // 0x1003B9E0
        if (0.0f < dmg) {  // (the curve's damage, before the bonuses)
            pafMessageSend(target, type, dir, sent, 0.0f, owner_, zp, weaponType_, 0, 0, DamageInfoBodyPart{}, nullptr);
            cooling_.push_back({o, 0.0f});
        }
    }

    // 0x10041610 / 0x102DB610: valid players, smallest radius containing the actor (3D).
    if (shakePending_ && !m_ShakeCams.empty()) {
        PlayerManager* pm = PlayerManager::instance();
        for (i32 i = 0; pm && i < 4; ++i) {
            Player* slot = pm->slot(i);
            if (!slot || slot->state != 0 || !slot->actor) continue;
            PlayableActor* actor = slot->actor;
            const Gear::Vec3 d = actor->object->posGet() - object->posGet();
            const f32 dist2 = d.y * d.y + d.x * d.x + d.z * d.z;
            const ShakeCam* pick = nullptr;

            for (const ShakeCam& entry : m_ShakeCams)
                if (dist2 <= entry.radius * entry.radius && (!pick || entry.radius < pick->radius)) pick = &entry;
            if (pick) actor->shakeAdd(pick->action, 0x16, -2.0f, true);
        }
    }

    shakePending_ = false;
}

void Effect_Explosion::stateGet(ExplosionState* out) const {
    out->state = machine_.leaf();
    out->weaponType = weaponType_;
    out->wait = wait_;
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
    if (weaponType_ == 0x52) {
        fallTo_ = fallDelta_ = {};
        Gear::Vec3 n = offset_;
        const f32 length = std::sqrt(n.y * n.y + n.x * n.x + n.z * n.z);
        if (n.x != 0.0f || n.y != 0.0f || n.z != 0.0f) n = n * (1.0f / length);
        const Gear::Vec3 pos = object->posGet() + n * 0.5f;
        object->posSet(&pos);
        fallFrom_ = pos;
        if (PlayerManager* pm = PlayerManager::instance())
            if (Player* player = pm->slot(0); player && player->actor) {
                const Gear::Vec3 d = player->actor->object->posGet() - pos;
                sounds_.play(oneShots_, d.y * d.y + d.x * d.x + d.z * d.z <= 81.0f ? 10 : 11, object, 0, false,
                             i64(0xFFFFFFFFu), -1, -1, 0);
            }
        if (!(std::fabs(offset_.x) > 1e-7f || std::fabs(offset_.y) > 1e-7f || std::fabs(offset_.z) > 1e-7f))
            n = object->sightGet();
        auto spawn = [&](u32 key) -> OBJRef* {
            OBJ* model = key ? g_ai_EngineInterface->objectGet(key) : nullptr;
            OBJ* copy = model ? ai.OBJ_DuplicatePosSet(model, &pos) : nullptr;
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
        } q[2];
        const Gear::Vec3 from[2] = {pos + n * 0.25f, pos + Gear::Vec3{0, 0, 0.1f}};
        const Gear::Vec3 delta[2] = {(n * 1.75f + n) * -1.0f, {0, 0, -20}};
        for (int i = 0; i < 2; ++i) {
            q[i].ray = phys.rayNew();
            q[i].params = phys.queryParamsNew();
            q[i].ray->set(&from[i], &delta[i]);
            q[i].params->queryMaskSet(0x52801u & ~0x6000u, 0);
            q[i].ray->commit();
            q[i].params->commit();
            q[i].result = phys.castRayWorld(2, phys.worldGet(0), q[i].ray, 1, q[i].params);
        }

        phys.queriesRun(2);
        const physics::CastHit* wall = q[0].result && q[0].result->countGet() ? q[0].result->hitGet(0) : nullptr;
        const Gear::Vec3 sight = wall ? wall->normal : n * -1.0f;

        if (OBJ* falling = ai.SCR_ObjRefResolve(falling_)) {
            Gear::Vec3 banking = falling->bankingGet();
            falling->sightBankingSet(&sight, &banking);
            banking = falling->bankingGet();
            if (OBJ* glass = ai.SCR_ObjRefResolve(glass_)) glass->sightBankingSet(&sight, &banking);
        }

        const physics::CastHit* floor = q[1].result && q[1].result->countGet() ? q[1].result->hitGet(0) : nullptr;
        fallTo_ = floor ? floor->position : pos;
        fallDelta_ = fallFrom_ - fallTo_;
        for (auto& query : q) {
            if (query.result) phys.resultRelease(query.result);
            phys.rayRelease(query.ray);
            phys.queryParamsRelease(query.params);
        }
    }

    waitElapsed_ = 0;
    wait_ *= std::sqrt(fallDelta_.x * fallDelta_.x + fallDelta_.y * fallDelta_.y + fallDelta_.z * fallDelta_.z);
}

void Effect_Explosion::state7Update(f32 dt) {
    // 0x1003F000 / 0x10042BF0. Completion uses the falling copy's last position,
    // not an extra snap to the destination; the original advances the clock last.
#pragma clang fp contract(off)
    const auto& ai = *g_AIFunctionTable;
    OBJ* falling = ai.SCR_ObjRefResolve(falling_);
    if (waitElapsed_ < wait_) {
        if (falling && wait_ > 0 &&
            (std::fabs(fallDelta_.x) > 1e-7f || std::fabs(fallDelta_.y) > 1e-7f || std::fabs(fallDelta_.z) > 1e-7f)) {
            const f32 t = std::clamp(waitElapsed_ / wait_, 0.0f, 1.0f);
            const Gear::Vec3 p = (fallTo_ - fallFrom_) * t + fallFrom_;
            falling->posSet(&p);
        }
    } else {
        waiting_ = false;
        if (falling) {
            const Gear::Vec3 p = falling->posGet();
            object->posSet(&p);
            if (auto* fx = instanceOf<SFX_ParticuleAutoDestroy>(falling))
                fx->canBeDestroyedSet(true, true);
            else
                ai.OBJ_DestroyRequest(falling);
            fallTo_ = fallFrom_ = {};
        }

        machine_.post(7);
    }

    waitElapsed_ += dt;
}

}  // namespace Rabbids
