#include "rabbids/managers/gmat_manager.h"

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
        penetratingCoef_[i] =
            Tuning(manager.element("m_ListPenetratingCoefByGMat", i), "rabbids::GMat_Paramaters").f("m_PenetratingCoef");
    for (size_t i = 0, n = manager.arraySize("m_ListPenetratingCoefByGMat"); i < n && i < lookThrough_.size(); i++)
        lookThrough_[i] =
            Tuning(manager.element("m_ListPenetratingCoefByGMat", i), "rabbids::GMat_Paramaters").b("m_LookThrough");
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

}  // namespace rabbids
