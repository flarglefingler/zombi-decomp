// CAM_PlayableActorCamera's custom camera (mode 5): m_CustomCam_Object (GPE_Camera.obj, in
// _kit_PC_character), a skeleton whose camera bone (0x9CC8DB4C) and target bone (0x4D0FA0DC) its
// actions (GPE_Camera.aci) move, put on an object (the backpack's: the actor's) and played the
// action whose view the puppet sees best. docs/player.md, Camera, The third person's views.
#include "rabbids/camera/cam_playable_actor_camera.h"

#include <cmath>

#include "abi/ai_engine_interface.h"
#include "abi/physics.h"
#include "rabbids/entity/entity.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/random.h"
#include "rabbids/vector.h"

#pragma clang fp contract(off)

namespace rabbids {

namespace {

constexpr u32 kCameraBone = 0x9CC8DB4C;
constexpr u32 kTargetBone = 0x4D0FA0DC;

}  // namespace

void CAM_PlayableActorCamera::customInit() {
    // 0x10195860's part: the object (+0x144, the reflection's reference) applied a rank before the
    // camera, its action kit (MDF 0xF, +0x258) and skeleton (MDF 6, +0x25C)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!custom_ && customObjectKey_) custom_ = g_ai_EngineInterface->zd_KitObjectGet(customObjectKey_);
    if (!custom_) return;
    ai.OBJ_ApplyRankSet(custom_, ai.OBJ_ApplyRankGet(object) - 1);
    customKit_ = ai.OBJ_MDFGet(custom_, 0xF, 0);
    customSkeleton_ = ai.OBJ_MDFGet(custom_, 6, 0);
}

void CAM_PlayableActorCamera::customSet(const zd_CamModeParams& q) {
    // 0x10193060, mode 5: the object takes the block's object's transform (OBJ_RejoinAndOrient), then
    // the block's matrix in it, and follows it (OBJ_HieSetFather); the block's actions (+0x260),
    // the first played, or with more than one the pick's (0x101936C0)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (custom_) {
        ai.OBJ_RejoinAndOrient(custom_, q.object);
        core::Mat4 c;
        custom_->zd_MatrixGetM44(&c);
        c = mulRows(q.matrix, c);
        custom_->zd_MatrixSetM44(&c);  // OBJ_MatrixSetM44 (1108), the object's vt+0x40
        ai.OBJ_HieSetFather(custom_, q.object);
    }

    customActions_ = q.actions;
    customAction_ = 0;
    customTime_ = 0.0f;
    if (customActions_.size() > 1) {
        customAction_ = -1;
        customAction_ = customPick();
    }

    // (With no action the DLL reads the list's first slot all the same: no block here has none)
    if (customAction_ != -1 && size_t(customAction_) < customActions_.size())
        ai.ACT_CurSet(customKit_, customActions_[size_t(customAction_)], 0);
}

i32 CAM_PlayableActorCamera::customPick() {
    // 0x101936C0: for each action, its camera bone and target bone at its end (ACT_ActionDurationGet,
    // ACT_ActionItemBonePosGet, item 0) through the object's matrix; the target kept within the
    // puppet's body (the line of its DYN's shape 0 raised by its size, up a metre or, with an actor,
    // to its shape 2, nearest its eye); a ray from the target to the camera (any 0x1047, the puppet
    // left out) in query context 2. With the current action unset or blocked: when none is clear the
    // one blocked farthest along its ray, else a random clear one; with the current one clear, none.
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!target_) return -1;
    HumanPuppet* p = target_->puppet();
    if (!p) return -1;
    zd_MDF* dyn = p->dyn();  // +0x1F8
    if (!dyn || !custom_) return -1;
    core::Mat4 c, pm;
    custom_->zd_MatrixGetM44(&c);
    p->object->zd_MatrixGetM44(&pm);
    const f32* P = pm.m;
    core::Vec3 l;
    ai.DYN_ZDMLocalPosGet(dyn, 0, &l);
    const core::Vec3 r0{(P[4] * l.y + P[0] * l.x) + P[8] * l.z, (P[5] * l.y + P[1] * l.x) + P[9] * l.z,
                        (P[6] * l.y + P[2] * l.x) + P[10] * l.z};
    core::Vec3 a{P[12] + r0.x, P[13] + r0.y, P[14] + r0.z};
    const f32 size = ai.DYN_ZDMSizeGet(dyn, 0);

    a = {P[8] * size + a.x, P[9] * size + a.y, P[10] * size + a.z};
    core::Vec3 b;
    if (Entity* actor = p->entity()) {  // +0xBC
        if (ai.DYN_ZDMTypeGet(dyn, 2) == -1) {
            b = {P[8] + a.x, P[9] + a.y, P[10] + a.z};
        } else {
            core::Vec3 l2;
            ai.DYN_ZDMLocalPosGet(dyn, 2, &l2);
            const core::Vec3 r2{(P[4] * l2.y + P[0] * l2.x) + P[8] * l2.z, (P[5] * l2.y + P[1] * l2.x) + P[9] * l2.z,
                                (P[6] * l2.y + P[2] * l2.x) + P[10] * l2.z};
            b = {P[12] + r2.x, P[13] + r2.y, P[14] + r2.z};
        }

        b = closestOnSegment(actor->eye(), a, b);  // vt+0x5C
    } else {
        b = {P[8] + a.x, P[9] + a.y, P[10] + a.z};
    }

    physics::Interface& physics = *g_physics_Interface;
    const size_t n = customActions_.size();
    struct Cast {
        physics::zd_Ray* ray = nullptr;
        physics::zd_QueryParams* params = nullptr;
        physics::zd_Result* result = nullptr;
    };

    std::vector<Cast> casts(n);
    std::vector<f32> fractions(n, 0.0f);
    for (size_t i = 0; i < n; i++) {
        Cast& k = casts[i];
        k.params = physics.zd_QueryParamsNew();  // vt+0xF4
        k.ray = physics.zd_RayNew();             // vt+0xBC
        const i64 act = customActions_[i];
        const f32 d = ai.ACT_ActionDurationGet(customKit_, act, 0);
        core::Mat4 cam, tgt;

        ai.ACT_ActionItemBonePosGet(customKit_, act, 0, d, kCameraBone, &cam);
        ai.ACT_ActionItemBonePosGet(customKit_, act, 0, d, kTargetBone, &tgt);
        cam = mulRows(cam, c);
        tgt = mulRows(tgt, c);
        const core::Vec3 camPos{cam.m[12], cam.m[13], cam.m[14]};
        core::Vec3 t{tgt.m[12], tgt.m[13], tgt.m[14]};
        const core::Vec3 q = projectOnLine(t, a, b);  // 0x10300F50
        const f32 dx = q.x - t.x, dy = q.y - t.y, dz = q.z - t.z;

        if (size < std::sqrt((dy * dy + dx * dx) + dz * dz)) {
            const f32 sx = t.x - q.x, sy = t.y - q.y, sz = t.z - q.z;
            const f32 inv = 1.0f / std::sqrt((sy * sy + sx * sx) + sz * sz);
            const f32 kk = size * 0.95f;

            t = {sx * inv * kk + q.x, sy * inv * kk + q.y, sz * inv * kk + q.z};
        }

        const core::Vec3 dir{camPos.x - t.x, camPos.y - t.y, camPos.z - t.z};
        k.ray->zd_Set(&t, &dir);
        k.params->zd_QueryMaskSet(0x1047, 0);  // +0x10 / +0x14
        k.params->zd_IgnoreObject(p->object);
        physics::zd_World* world = physics.zd_WorldGet(0);
        k.ray->zd_Commit();
        k.params->zd_Commit();
        k.result = physics.zd_CastRayWorld(2, world, k.ray, 1, k.params);
    }

    physics.zd_QueriesRun(2);  // vt+0xFC(2)
    i32 best = -1, clear = 0;
    f32 bestF = 0.0f;
    for (size_t i = 0; i < n; i++) {
        const Cast& k = casts[i];
        if (!k.result || k.result->zd_CountGet() == 0) {
            clear++;
            best = -1;
            bestF = -1.0f;
            fractions[i] = -1.0f;
        } else {
            const physics::zd_CastHit* h = k.result->zd_HitGet(0);
            const f32 f = (h ? h->distance : 0.0f) / k.ray->zd_LengthGet();  // +0x34 / the ray's +0x1C
            fractions[i] = f;
            if (0.0f <= bestF && bestF < f) {
                best = i32(i);
                bestF = f;
            }
        }
    }

    i32 pick = -1;
    if (customAction_ < 0 || 0.0f <= fractions[size_t(customAction_)]) {
        if (0.0f <= bestF) {
            pick = best;
        } else {
            i32 skip = i32(g_zd_Random.step()) % (clear < 0 ? -clear : clear);
            for (size_t j = 0; j < n; j++)
                if (fractions[j] < 0.0f) {
                    if (skip > 0) {
                        skip--;
                    } else {
                        pick = i32(j);
                        break;
                    }
                }
        }
    }

    // 0x1003EC90(3): the casts let go
    for (Cast& k : casts) {
        if (k.result) physics.zd_ResultRelease(k.result);
        physics.zd_QueryParamsRelease(k.params);
        physics.zd_RayRelease(k.ray);
    }

    return pick;
}

}  // namespace rabbids
