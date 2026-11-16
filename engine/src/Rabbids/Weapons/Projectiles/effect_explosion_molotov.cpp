#include "Rabbids/Weapons/Projectiles/effect_explosion.h"

#include <algorithm>
#include <cmath>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Effects/sfx_particule_auto_destroy.h"

namespace rabbids {

void Effect_Explosion::state7Enter() {
    // 0x1003FE70: glass breaks at impact; the burning liquid falls to the floor
    // before state 8 deploys the lasting zone. The wait is seconds per metre.
#pragma clang fp contract(off)
    const auto& ai = *g_AIFunctionTable;
    if (weaponType_ == 0x52) {
        fallTo_ = fallDelta_ = {};
        core::Vec3 n = offset_;
        const f32 length = std::sqrt(n.y * n.y + n.x * n.x + n.z * n.z);
        if (n.x != 0.0f || n.y != 0.0f || n.z != 0.0f) n = n * (1.0f / length);
        const core::Vec3 pos = object->posGet() + n * 0.5f;
        object->posSet(&pos);
        fallFrom_ = pos;
        if (PlayerManager* pm = PlayerManager::instance())
            if (Player* player = pm->slot(0); player && player->actor) {
                const core::Vec3 d = player->actor->object->posGet() - pos;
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
        const core::Vec3 from[2] = {pos + n * 0.25f, pos + core::Vec3{0, 0, 0.1f}};
        const core::Vec3 delta[2] = {(n * 1.75f + n) * -1.0f, {0, 0, -20}};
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
        const core::Vec3 sight = wall ? wall->normal : n * -1.0f;

        if (OBJ* falling = ai.SCR_ObjRefResolve(falling_)) {
            core::Vec3 banking = falling->bankingGet();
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
            const core::Vec3 p = (fallTo_ - fallFrom_) * t + fallFrom_;
            falling->posSet(&p);
        }
    } else {
        waiting_ = false;
        if (falling) {
            const core::Vec3 p = falling->posGet();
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

}  // namespace rabbids
