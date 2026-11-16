#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

#include <cmath>
#include "Abi/Physics.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/Puppet.h"

namespace rabbids {
void Weapon_Entity::trapPlace() {
    // 0x10055620's types 302/303: a 2.5 m ground ray, half a metre above the owner's
    // kind-0 puppet, ahead by its first DYN shape's size minus 0.2 m. Mask 1, context/world 0.
    auto* puppet = owner_ && owner_->puppet() ? owner_->puppet()->puppetOfKind(0) : nullptr;
    if (!puppet) return;
    const auto& ai = *g_AIFunctionTable;
    Gear::Vec3 from = puppet->object->posGet();
    if (puppet->dyn()) {
        const f32 size = ai.DYN_ZDMSizeGet(puppet->dyn(), 0) - .2f;
        const auto forward = puppet->object->sightGet();
        from.x += forward.x * size;
        from.y += forward.y * size;
        from.z += forward.z * size;
    }

    from.z += .5f;
    const Gear::Vec3 delta{0, 0, -2.5f};
    auto& phys = *g_physics_Interface;
    auto* params = phys.queryParamsNew();
    auto* ray = phys.rayNew();

    ray->set(&from, &delta);
    params->queryMaskSet(1, 0);
    if (holderObject_) params->ignoreObject(holderObject_);
    ray->commit();
    params->commit();
    auto* result = phys.castRayWorld(0, phys.worldGet(0), ray, 1, params);
    phys.queriesRun(0);
    if (result && result->countGet() > 0) {
        const auto* hit = result->hitGet(0);
        const auto pos = hit->position;
        if (std::fabs(pos.x) > 1e-7f || std::fabs(pos.y) > 1e-7f || std::fabs(pos.z) > 1e-7f) {
            // 0x10051DD0: copy at the hit, keep its sight while turning its banking to the
            // normal, apply/render and parent it to the hit object. The function returns 1
            // even without a projectile template/copy; the caller still counts the shot.
            OBJ* model = m_Projectile_Obj ? g_ai_EngineInterface->objectGet(m_Projectile_Obj) : nullptr;
            OBJ* copy = model ? ai.OBJ_DuplicatePosSet(model, &pos) : nullptr;
            placedTrap_ = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
            if (copy) {
                const auto normal = hit->normal, sight = copy->sightGet();
                if (std::fabs(normal.x) > 1e-7f || std::fabs(normal.y) > 1e-7f || std::fabs(normal.z) > 1e-7f)
                    copy->bankingSightSet(&normal, &sight);
                ai.OBJ_ControlApplySet(copy, 1);
                ai.OBJ_ControlRenderSet(copy, 1);
                if (OBJ* parent = hit->objectGet()) ai.OBJ_HieSetFather(copy, parent);
            }

            shotCounted();
        }
    }

    if (result) phys.resultRelease(result);
    phys.queryParamsRelease(params);
    phys.rayRelease(ray);
}
} // namespace rabbids
