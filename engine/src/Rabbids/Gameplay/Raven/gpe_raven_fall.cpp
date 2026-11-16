#include "Rabbids/Gameplay/Raven/gpe_raven.h"

#include <array>
#include <cmath>

#include "Abi/physics.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Audio/Sound/sound_manager.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {

void GPE_Raven::fallUpdate(f32 dt) {
    // 0x10181B60: one motion ray and five downward ground rays, all in context 2.
    const core::Vec3 position = object->posGet();
    speed_ += (terminalSpeed_ - speed_) * dt;
    core::Vec3 delta = (object->sightGet() * 0.08f + velocity_ - core::Vec3{0, 0, 1}) * (dt * speed_);
    if (bounced_) delta = rotateCW(delta, 3.1415927f, {0, 0, 1});
    if ((std::fabs(velocity_.x) > 1e-7f || std::fabs(velocity_.y) > 1e-7f || std::fabs(velocity_.z) > 1e-7f) &&
        core::dot(velocity_, velocity_) > 0.001f)
        velocity_ = velocity_ - velocity_ * 0.25f;
    else
        velocity_ = {};

    auto& physics = *g_physics_Interface;
    struct Query {
        physics::Ray* ray;
        physics::QueryParams* params;
        physics::Result* result;
    };

    std::array<Query, 6> queries{};
    const core::Vec3 offsets[] = {{0, 0, 0.1f}, {0.1f, 0, 0.1f}, {0, 0.1f, 0.1f}, {-0.1f, 0, 0.1f}, {0, -0.1f, 0.1f}};
    for (size_t i = 0; i < queries.size(); ++i) {
        Query& query = queries[i];
        query.ray = physics.rayNew();
        query.params = physics.queryParamsNew();
        const core::Vec3 origin = i == 0 ? position - delta * 0.2f : position + offsets[i - 1];
        const core::Vec3 rayDelta = i == 0 ? delta * 1.7f : core::Vec3{0, 0, -0.5f};
        query.ray->set(&origin, &rayDelta);
        query.params->queryMaskSet(0x801, 0);
        query.ray->commit();
        query.params->commit();
        query.result = physics.castRayWorld(2, physics.worldGet(0), query.ray, 1, query.params);
    }

    physics.queriesRun(2);
    const auto hitAt = [&](size_t i) -> const physics::CastHit* {
        const auto* result = queries[i].result;
        return result && result->countGet() ? result->hitGet(0) : nullptr;
    };
    const auto groundFind = [&] {
        for (size_t i = 1; i < queries.size(); ++i) {
            if (const auto* hit = hitAt(i); hit && !grounded_) {
                grounded_ = true;
                groundPosition_ = hit->position;
                groundNormal_ = hit->normal;
            }
        }
    };

    const auto land = [&] {
        object->posSet(&groundPosition_);
        const core::Vec3 sight = object->sightGet();
        object->bankingSightSet(&groundNormal_, &sight);
        deathAction_ = 0x35;
        g_AIFunctionTable->ACT_CurSet(action_, deathAction_, 0);
        dead_ = true;
    };

    if (const auto* hit = hitAt(0)) {
        const u32 material = hit->materialGet();
        if (material == 0x14 || material == 0x12 || material == 0x13) {
            if (AIManager* manager = AIManager::instance(); manager && manager->sound())
                manager->sound()->animalWater(object);
        }

        groundPosition_ = hit->position;
        groundNormal_ = hit->normal;
        groundFind();
        if (grounded_) {
            land();
        } else {
            if (!bounced_) delta = rotateCW(delta, 3.1415927f, {0, 0, 1});
            const core::Vec3 next = position + delta;
            object->posSet(&next);
            bounced_ = true;
        }
    } else {
        if (deathAction_ == 0x34 || (deathAction_ == 0x32 && fallTime_ >= 0.09f)) {
            groundFind();
            if (grounded_) land();
        }

        if (!grounded_) {
            const core::Vec3 next = position + delta;
            object->posSet(&next);
        }
    }

    fallTime_ += dt;
    for (Query& query : queries) {
        if (query.result) physics.resultRelease(query.result);
        physics.queryParamsRelease(query.params);
        physics.rayRelease(query.ray);
    }
}

}  // namespace rabbids
