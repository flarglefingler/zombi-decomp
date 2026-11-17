#include "Rabbids/Managers/GameMaterialManagers.h"

#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"

// GameMaterialManagers (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   gmat_manager.cpp                  (no class of its own)
//   material_association_manager.cpp  (no class of its own)

namespace Rabbids {

namespace {
GMatManager* g_instance = nullptr;
}

GMatManager::GMatManager(const reflx::View& manager) {
    m_Direction_CoefAdd = Tuning(manager, kClassName).f("m_Direction_CoefAdd");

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
        m_Materials.push_back(d);
    }

    // m_AudioStimulusData (+0x104: 12-byte records, the main character's noise by game material)
    for (size_t i = 0, n = manager.arraySize("m_AudioStimulusData"); i < n; i++) {
        const Tuning record(manager.element("m_AudioStimulusData", i),
                            "rabbids::GMatManager::MainCharacterAudioStimulusData");
        AudioStimulus a;

        a.materialType = record.i("m_MatType");
        a.distanceBySpeed = curveGet(record.key("m_DistanceBySpeed"));
        m_AudioStimulusData.push_back(a);
    }
}

f32 GMatManager::penetratingCoef(u32 gameMaterial) const {
    // 0x102A9020: the list's coefficient, 100 past it
    return gameMaterial < 0x18 ? penetratingCoef_[gameMaterial] : 100.0f;
}

GMatManager::~GMatManager() {
    if (g_instance == this) g_instance = nullptr;
}

void GMatManager::init() { g_instance = this; }

GMatManager* GMatManager::instance() { return g_instance; }

u32 GMatManager::groundRay(const Gear::Vec3& start, const Gear::Vec3& dir, OBJ* ignore, OBJ** hitObject,
                           Gear::Vec3* hitPosition) const {
    // 0x102A9050
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = physics.rayNew();                     // vt+0xBC
    const f32 k = m_Direction_CoefAdd;
    const Gear::Vec3 delta{dir.x * k, dir.y * k, dir.z * k};
    const Gear::Vec3 origin{start.x - dir.x * 0.5f, start.y - dir.y * 0.5f, start.z - dir.z * 0.5f};

    ray->set(&origin, &delta);                   // ray vt+8
    if (ignore) params->ignoreObject(ignore);    // params vt+0xC
    physics::World* world = physics.worldGet(0);  // vt+0x1C
    ray->commit();                               // ray vt+0x10
    params->commit();                            // params vt+8
    physics::Result* result = physics.castRayWorld(0, world, ray, 1, params);  // vt+0x84
    physics.queriesRun(0);                       // vt+0xFC
    u32 material = 0;
    if (result && result->countGet() != 0) {
        if (const physics::CastHit* hit = result->hitGet(0)) {
            *hitObject = hit->objectGet();       // hit vt+0x14
            material = hit->materialGet();       // hit vt+0xC
            if (hitPosition) *hitPosition = hit->position;  // +0x1C
        }
    }

    if (result) physics.resultRelease(result);   // vt+0xB8
    physics.queryParamsRelease(params);          // vt+0xF8
    physics.rayRelease(ray);                     // vt+0xC0
    return material;
}

i32 GMatManager::materialRay(const Gear::Vec3& start, const Gear::Vec3& dir, OBJ* ignore, OBJ** hitObject) const {
    // 0x102A8CF0: the ground ray's cast (0x102A9050) with the query mask 0x801 and the hit's game
    // material (vt+0x10) instead of its sound id (vt+0xC)
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();  // vt+0xF4
    physics::Ray* ray = physics.rayNew();                     // vt+0xBC
    const f32 k = m_Direction_CoefAdd;
    const Gear::Vec3 delta{dir.x * k, dir.y * k, dir.z * k};
    const Gear::Vec3 origin{start.x - dir.x * 0.5f, start.y - dir.y * 0.5f, start.z - dir.z * 0.5f};

    ray->set(&origin, &delta);                   // ray vt+8
    params->queryMaskSet(0x801, 0);              // params +0x10, +0x14
    if (ignore) params->ignoreObject(ignore);    // params vt+0xC
    physics::World* world = physics.worldGet(0);  // vt+0x1C
    ray->commit();                               // ray vt+0x10
    params->commit();                            // params vt+8
    physics::Result* result = physics.castRayWorld(0, world, ray, 1, params);  // vt+0x84
    physics.queriesRun(0);                       // vt+0xFC
    i32 material = -1;
    if (result && result->countGet() != 0) {
        if (const physics::CastHit* hit = result->hitGet(0)) {
            *hitObject = hit->objectGet();             // hit vt+0x14
            material = i32(hit->gameMaterialGet());    // hit vt+0x10
        }
    }

    if (result) physics.resultRelease(result);   // vt+0xB8
    physics.queryParamsRelease(params);          // vt+0xF8
    physics.rayRelease(ray);                     // vt+0xC0
    return material;
}

const GMatManager::Damage* GMatManager::damageRecordListed(i32 gameMaterial) const {
    // 0x102A8F30: a linear search by id
    for (const Damage& d : m_Materials)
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
    for (const AudioStimulus& a : m_AudioStimulusData) {
        if (a.materialType != gameMaterial) continue;
        if (!a.distanceBySpeed) return 0.0f;
        f32 t = std::fabs(speed) / maxSpeed;
        if (1.0f - t < 0.0f) t = 1.0f;

        return g_AIFunctionTable->MTH_FloatCurve(a.distanceBySpeed, t);
    }

    return 0.0f;
}

MaterialAssociationManager::MaterialAssociationManager(const reflx::View& values) {
    for (size_t i = 0, n = values.arraySize("m_AssocList"); i < n; ++i) {
        const reflx::View row = values.element("m_AssocList", i);
        associations_.push_back({row.structField("m_HumanMtaId").i32Field("m_value").value_or(0),
                                 row.structField("m_ZombieMtaId").i32Field("m_value").value_or(0)});
    }
}

void MaterialAssociationManager::init() {
    if (CharactersCyclingManager* c = CharactersCyclingManager::instance()) c->materialAssociationsSet(this);
}

i32 MaterialAssociationManager::zombieMaterial(i32 humanMaterial) const {
    for (const Association& row : associations_)
        if (row.human == humanMaterial) return row.zombie;
    return humanMaterial;
}

}  // namespace Rabbids
