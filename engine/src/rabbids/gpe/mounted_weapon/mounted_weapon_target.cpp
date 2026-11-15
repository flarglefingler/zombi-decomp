#include "rabbids/gpe/mounted_weapon/mounted_weapon.h"

#include "abi/physics.h"
#include "rabbids/bunny/bunny_puppet.h"
#include "rabbids/class_registration.h"
#include "rabbids/entity/actor.h"
#include "rabbids/gpe/raven/gpe_raven.h"
#include "rabbids/interfaces.h"

namespace rabbids {

bool MountedWeapon::targetHit() const {
    // 0x1015A490: a 150-m muzzle ray, mask 0x10000, context/world 0, one hit.
    core::Vec3 origin, sight;
    g_AIFunctionTable->SKL_GlobalTranslationGet(skeleton_, 0xF1F657E4, &origin);
    g_AIFunctionTable->SKL_GlobalSightGet(skeleton_, 0xF1F657E4, &sight);
    const core::Vec3 delta = sight * 150.0f;
    auto& physics = *g_physics_Interface;
    auto* params = physics.zd_QueryParamsNew();
    auto* ray = physics.zd_RayNew();

    ray->zd_Set(&origin, &delta);
    params->zd_QueryMaskSet(0x10000, 0);
    ray->zd_Commit();
    params->zd_Commit();
    auto* result = physics.zd_CastRayWorld(0, physics.zd_WorldGet(0), ray, 1, params);
    physics.zd_QueriesRun(0);
    bool target = result && result->zd_CountGet() != 0;
    if (target) {
        zd_OBJ* hit = result->zd_HitGet(0)->zd_ObjectGet();
        if (BunnyPuppet* puppet = instanceOf<BunnyPuppet>(hit)) {
            if (puppet->category(6))
                target = false;
            else if (Actor* actor = dynamic_cast<Actor*>(puppet->entity()))
                target = actor->health() > 0;
        }

        if (target)
            if (GPE_Raven* raven = instanceOf<GPE_Raven>(hit)) target = !raven->dead();
    }

    if (result) physics.zd_ResultRelease(result);
    physics.zd_QueryParamsRelease(params);
    physics.zd_RayRelease(ray);
    return target;
}

}  // namespace rabbids
