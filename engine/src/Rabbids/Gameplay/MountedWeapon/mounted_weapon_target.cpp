#include "Rabbids/Gameplay/MountedWeapon/mounted_weapon.h"

#include "Abi/physics.h"
#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Entity/actor.h"
#include "Rabbids/Gameplay/Raven/gpe_raven.h"
#include "Rabbids/Library/interfaces.h"

namespace rabbids {

bool MountedWeapon::targetHit() const {
    // 0x1015A490: a 150-m muzzle ray, mask 0x10000, context/world 0, one hit.
    core::Vec3 origin, sight;
    g_AIFunctionTable->SKL_GlobalTranslationGet(skeleton_, 0xF1F657E4, &origin);
    g_AIFunctionTable->SKL_GlobalSightGet(skeleton_, 0xF1F657E4, &sight);
    const core::Vec3 delta = sight * 150.0f;
    auto& physics = *g_physics_Interface;
    auto* params = physics.queryParamsNew();
    auto* ray = physics.rayNew();

    ray->set(&origin, &delta);
    params->queryMaskSet(0x10000, 0);
    ray->commit();
    params->commit();
    auto* result = physics.castRayWorld(0, physics.worldGet(0), ray, 1, params);
    physics.queriesRun(0);
    bool target = result && result->countGet() != 0;
    if (target) {
        OBJ* hit = result->hitGet(0)->objectGet();
        if (BunnyPuppet* puppet = instanceOf<BunnyPuppet>(hit)) {
            if (puppet->category(6))
                target = false;
            else if (Actor* actor = dynamic_cast<Actor*>(puppet->entity()))
                target = actor->health() > 0;
        }

        if (target)
            if (GPE_Raven* raven = instanceOf<GPE_Raven>(hit)) target = !raven->dead();
    }

    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.rayRelease(ray);
    return target;
}

}  // namespace rabbids
