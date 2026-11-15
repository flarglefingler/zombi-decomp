#include "rabbids/managers/gmat_manager.h"

#include <cmath>

#include "rabbids/curves.h"
#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

namespace {
GMatManager* g_instance = nullptr;
}

GMatManager::GMatManager(const reflx::View& manager) {
    directionCoefAdd_ = Tuning(manager, kClassName).f("m_Direction_CoefAdd");

    // m_ListPenetratingCoefByGMat (+0x30: a fixed array of 24 rabbids::GMat_Paramaters, 8 bytes
    // each: m_PenetratingCoef, m_LookThrough)
    for (size_t i = 0, n = manager.arraySize("m_ListPenetratingCoefByGMat"); i < n && i < penetratingCoef_.size(); i++)
        penetratingCoef_[i] = Tuning(manager.element("m_ListPenetratingCoefByGMat", i), "rabbids::GMat_Paramaters")
                                  .f("m_PenetratingCoef");
    for (size_t i = 0, n = manager.arraySize("m_ListPenetratingCoefByGMat"); i < n && i < lookThrough_.size(); i++)
        lookThrough_[i] =
            Tuning(manager.element("m_ListPenetratingCoefByGMat", i), "rabbids::GMat_Paramaters").b("m_LookThrough");

    // m_Materials (+0xF0: a list of 16-byte records, the damage by game material)
    for (size_t i = 0, n = manager.arraySize("m_Materials"); i < n; i++) {
        const Tuning record(manager.element("m_Materials", i), "rabbids::GMatManager::m_Materials");
        Damage d;
        d.id = record.i("m_Gmat_Id");
        d.humans = record.f("m_Damages_Humans");
        d.freaks = record.f("m_Damages_Freaks");
        d.timer = record.f("m_Timer_Damages");
        damages_.push_back(d);
    }

    // m_AudioStimulusData (+0x104: 12-byte records, the main character's noise by game material)
    for (size_t i = 0, n = manager.arraySize("m_AudioStimulusData"); i < n; i++) {
        const Tuning record(manager.element("m_AudioStimulusData", i),
                            "rabbids::GMatManager::MainCharacterAudioStimulusData");
        AudioStimulus a;

        a.materialType = record.i("m_MatType");
        a.distanceBySpeed = curveGet(record.key("m_DistanceBySpeed"));
        audioStimuli_.push_back(a);
    }
}

f32 GMatManager::penetratingCoef(u32 gameMaterial) const {
    // 0x102A9020: the list's coefficient, 100 past it
    return gameMaterial < 0x18 ? penetratingCoef_[gameMaterial] : 100.0f;
}

GMatManager::~GMatManager() {
    if (g_instance == this) g_instance = nullptr;
}

void GMatManager::zd_Init() { g_instance = this; }

GMatManager* GMatManager::instance() { return g_instance; }

u32 GMatManager::groundRay(const core::Vec3& start, const core::Vec3& dir, zd_OBJ* ignore, zd_OBJ** hitObject,
                           core::Vec3* hitPosition) const {
    // 0x102A9050
    physics::Interface& physics = *g_physics_Interface;
    physics::zd_QueryParams* params = physics.zd_QueryParamsNew();  // vt+0xF4
    physics::zd_Ray* ray = physics.zd_RayNew();                     // vt+0xBC
    const f32 k = directionCoefAdd_;
    const core::Vec3 delta{dir.x * k, dir.y * k, dir.z * k};
    const core::Vec3 origin{start.x - dir.x * 0.5f, start.y - dir.y * 0.5f, start.z - dir.z * 0.5f};

    ray->zd_Set(&origin, &delta);                   // ray vt+8
    if (ignore) params->zd_IgnoreObject(ignore);    // params vt+0xC
    physics::zd_World* world = physics.zd_WorldGet(0);  // vt+0x1C
    ray->zd_Commit();                               // ray vt+0x10
    params->zd_Commit();                            // params vt+8
    physics::zd_Result* result = physics.zd_CastRayWorld(0, world, ray, 1, params);  // vt+0x84
    physics.zd_QueriesRun(0);                       // vt+0xFC
    u32 material = 0;
    if (result && result->zd_CountGet() != 0) {
        if (const physics::zd_CastHit* hit = result->zd_HitGet(0)) {
            *hitObject = hit->zd_ObjectGet();       // hit vt+0x14
            material = hit->zd_MaterialGet();       // hit vt+0xC
            if (hitPosition) *hitPosition = hit->position;  // +0x1C
        }
    }

    if (result) physics.zd_ResultRelease(result);   // vt+0xB8
    physics.zd_QueryParamsRelease(params);          // vt+0xF8
    physics.zd_RayRelease(ray);                     // vt+0xC0
    return material;
}

i32 GMatManager::materialRay(const core::Vec3& start, const core::Vec3& dir, zd_OBJ* ignore, zd_OBJ** hitObject) const {
    // 0x102A8CF0: the ground ray's cast (0x102A9050) with the query mask 0x801 and the hit's game
    // material (vt+0x10) instead of its sound id (vt+0xC)
    physics::Interface& physics = *g_physics_Interface;
    physics::zd_QueryParams* params = physics.zd_QueryParamsNew();  // vt+0xF4
    physics::zd_Ray* ray = physics.zd_RayNew();                     // vt+0xBC
    const f32 k = directionCoefAdd_;
    const core::Vec3 delta{dir.x * k, dir.y * k, dir.z * k};
    const core::Vec3 origin{start.x - dir.x * 0.5f, start.y - dir.y * 0.5f, start.z - dir.z * 0.5f};

    ray->zd_Set(&origin, &delta);                   // ray vt+8
    params->zd_QueryMaskSet(0x801, 0);              // params +0x10, +0x14
    if (ignore) params->zd_IgnoreObject(ignore);    // params vt+0xC
    physics::zd_World* world = physics.zd_WorldGet(0);  // vt+0x1C
    ray->zd_Commit();                               // ray vt+0x10
    params->zd_Commit();                            // params vt+8
    physics::zd_Result* result = physics.zd_CastRayWorld(0, world, ray, 1, params);  // vt+0x84
    physics.zd_QueriesRun(0);                       // vt+0xFC
    i32 material = -1;
    if (result && result->zd_CountGet() != 0) {
        if (const physics::zd_CastHit* hit = result->zd_HitGet(0)) {
            *hitObject = hit->zd_ObjectGet();             // hit vt+0x14
            material = i32(hit->zd_GameMaterialGet());    // hit vt+0x10
        }
    }

    if (result) physics.zd_ResultRelease(result);   // vt+0xB8
    physics.zd_QueryParamsRelease(params);          // vt+0xF8
    physics.zd_RayRelease(ray);                     // vt+0xC0
    return material;
}

const GMatManager::Damage* GMatManager::damageRecordListed(i32 gameMaterial) const {
    // 0x102A8F30: a linear search by id
    for (const Damage& d : damages_)
        if (d.id == gameMaterial) return &d;
    return nullptr;
}

const GMatManager::Damage* GMatManager::damageRecord(i32 gameMaterial) {
    // 0x102A8EB0 (after the ray, 0x102A8CF0): the list's record, else for any id but -1 the default
    // record remade for that id (+0x114: the id, no damage to humans or freaks, 0.5 s)
    if (const Damage* d = damageRecordListed(gameMaterial)) return d;
    if (gameMaterial == -1) return nullptr;
    defaultDamage_ = Damage{};
    defaultDamage_.id = gameMaterial;
    defaultDamage_.humans = 0.0f;
    defaultDamage_.freaks = 0.0f;
    defaultDamage_.timer = 0.5f;

    return &defaultDamage_;
}

f32 GMatManager::audioStimulus(i32 gameMaterial, f32 speed, f32 maxSpeed) const {
    // 0x102A8F70: the first record of that material type; its curve, when it has one, at
    // |speed| / maxSpeed, which stays 1 past it (the test is 1 - t < 0)
    for (const AudioStimulus& a : audioStimuli_) {
        if (a.materialType != gameMaterial) continue;
        if (!a.distanceBySpeed) return 0.0f;
        f32 t = std::fabs(speed) / maxSpeed;
        if (1.0f - t < 0.0f) t = 1.0f;

        return g_AIFunctionTable->MTH_FloatCurve(a.distanceBySpeed, t);
    }

    return 0.0f;
}

}  // namespace rabbids
