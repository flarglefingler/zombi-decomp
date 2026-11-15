#include "rabbids/weapons/weapon_entity.h"

#include <cmath>
#include "abi/physics.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {
void Weapon_Entity::trapPlace() {
    // 0x10055620's types 302/303: a 2.5 m ground ray, half a metre above the owner's
    // kind-0 puppet, ahead by its first DYN shape's size minus 0.2 m. Mask 1, context/world 0.
    auto* puppet = owner_ && owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
    if (!puppet) return;
    const auto& ai = *g_AIFunctionTable;
    core::Vec3 from = puppet->object->zd_PosGet();
    if (puppet->dyn()) {
        const f32 size = ai.DYN_ZDMSizeGet(puppet->dyn(), 0) - .2f;
        const auto forward = puppet->object->zd_SightGet();
        from.x += forward.x * size;
        from.y += forward.y * size;
        from.z += forward.z * size;
    }

    from.z += .5f;
    const core::Vec3 delta{0, 0, -2.5f};
    auto& phys = *g_physics_Interface;
    auto* params = phys.zd_QueryParamsNew();
    auto* ray = phys.zd_RayNew();

    ray->zd_Set(&from, &delta);
    params->zd_QueryMaskSet(1, 0);
    if (holderObject_) params->zd_IgnoreObject(holderObject_);
    ray->zd_Commit();
    params->zd_Commit();
    auto* result = phys.zd_CastRayWorld(0, phys.zd_WorldGet(0), ray, 1, params);
    phys.zd_QueriesRun(0);
    if (result && result->zd_CountGet() > 0) {
        const auto* hit = result->zd_HitGet(0);
        const auto pos = hit->position;
        if (std::fabs(pos.x) > 1e-7f || std::fabs(pos.y) > 1e-7f || std::fabs(pos.z) > 1e-7f) {
            // 0x10051DD0: copy at the hit, keep its sight while turning its banking to the
            // normal, apply/render and parent it to the hit object. The function returns 1
            // even without a projectile template/copy; the caller still counts the shot.
            zd_OBJ* model = projectileObj_ ? g_ai_EngineInterface->zd_ObjectGet(projectileObj_) : nullptr;
            zd_OBJ* copy = model ? ai.OBJ_DuplicatePosSet(model, &pos) : nullptr;
            placedTrap_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
            if (copy) {
                const auto normal = hit->normal, sight = copy->zd_SightGet();
                if (std::fabs(normal.x) > 1e-7f || std::fabs(normal.y) > 1e-7f || std::fabs(normal.z) > 1e-7f)
                    copy->zd_BankingSightSet(&normal, &sight);
                ai.OBJ_ControlApplySet(copy, 1);
                ai.OBJ_ControlRenderSet(copy, 1);
                if (zd_OBJ* parent = hit->zd_ObjectGet()) ai.OBJ_HieSetFather(copy, parent);
            }

            shotCounted();
        }
    }

    if (result) phys.zd_ResultRelease(result);
    phys.zd_QueryParamsRelease(params);
    phys.zd_RayRelease(ray);
}
} // namespace rabbids
