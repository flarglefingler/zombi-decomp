#include "Rabbids/Camera/CAM_PlayableActorCamera.h"

#include <cmath>

#include "Rabbids/Math/Vector.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Abi/Physics.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Abi/AiEngineInterface.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Audio/Music.h"

// CAM_PlayableActorCamera (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   cam_playable_actor_camera.cpp                 (no class of its own)
//   cam_playable_actor_camera_collision.cpp       (no class of its own)
//   cam_playable_actor_camera_custom.cpp          (no class of its own)
//   cam_playable_actor_camera_modes.cpp           (no class of its own)
//   cam_playable_actor_camera_third.cpp           (no class of its own)

namespace Rabbids {

void CAM_PlayableActorCamera::frameEnd() {
    // 0x10193660: the base's (0x10190910), then, with the game flags' bits 3, 4 and 8 clear (0x8,
    // 0x10, 0x100: the torch's own test) and the game manager's HUD gauges shown (0x10288C10), the
    // game manager's walk of the scannables (0x10289BA0)
    CAM_BaseCamera::frameEnd();
    const GameFlow* flow = GameFlow::instance();
    if (flow && (flow->flags() & (0x10u | 0x100u | 0x8u))) return;
    if (GameManager* gm = GameManager::instance(); gm && gm->hudGaugesShown()) gm->scannableMarkers();
}

CAM_PlayableActorCamera::CAM_PlayableActorCamera(const reflx::View& camera) : CAM_BaseCamera(camera) {
    // The registration 0x10195CD0's fields (the base's, m_DisplayTarget, m_Focale_Current and
    // m_cameraContext, read by CAM_BaseCamera)
    Tuning t(camera, kClassName);
    m_FirstToThirdBlendTime = t.f("m_FirstToThirdBlendTime");
    m_FirstToThirdBlendFactor = curveGet(t.key("m_FirstToThirdBlendFactor"));
    m_ThirdToFirstBlendTime = t.f("m_ThirdToFirstBlendTime");
    m_ThirdToFirstBlendFactor = curveGet(t.key("m_ThirdToFirstBlendFactor"));
    camMode_ = t.i("m_CamMode");
    m_Attached_To_Bone_Offset = t.v("m_Attached_To_Bone_Offset");
    m_Attached_To_Bone_Focale = t.f("m_Attached_To_Bone_Focale");
    m_Look_To_Aim_Offset = t.v("m_Look_To_Aim_Offset");
    m_Look_To_Aim_Focale = t.f("m_Look_To_Aim_Focale");
    m_Local_Offset = t.v("m_Local_Offset");
    localAngle_ = t.v("m_Local_Angle");
    m_Local_Offset_Focale = t.f("m_Local_Offset_Focale");
    m_Global_Offset = t.v("m_Global_Offset");
    globalAngle_ = t.v("m_Global_Angle");
    m_Global_Offset_Focale = t.f("m_Global_Offset_Focale");
    m_Attached_To_Object_Focale = t.f("m_Attached_To_Object_Focale");
    m_CustomCam_Focale = t.f("m_CustomCam_Focale");
    customObjectKey_ = t.key("m_CustomCam_Object");
    // (The constructor 0x10192890: +0x164 and +0x1A4 the identity, +0x1F8 too, +0x238 set.)
    // m_EmptyObject is null in the instance, so the view object is the camera itself (0x10195860)
}

void CAM_PlayableActorCamera::reset() {
    // 0x10192170: the base's (0x10190E80); the object's action kit (MDF 0xF, the shakes'
    // Cam_Shk.ack); +0xB8 cleared; not dead (without the death's sound)
    CAM_BaseCamera::reset();
    kit_ = g_AIFunctionTable->OBJ_MDFGet(object, 0xF, 0);
    if (dead_) dead_ = false;
}

void CAM_PlayableActorCamera::init() {
    // 0x10195860: first person; (0x10192030: the m_EmptyObject's bone link, none); the data's
    // blend times kept for the requests that don't give theirs; no request; the view limits
    // (+0x154: −1, 1, −1, 1) and the last view the identity; the custom camera's object (mode 5)
    // applied just before the camera, its action kit and skeleton; no custom action yet; the water
    // screen off (+0x300)
    mode_ = 1;
    waterScreen_ = false;
    firstToThirdTime0_ = m_FirstToThirdBlendTime;
    thirdToFirstTime0_ = m_ThirdToFirstBlendTime;
    request_ = 0;
    flag1ED_ = false;
    lag_[0] = lag_[1] = 0;
    limits_[0] = -1.0f;
    limits_[1] = 1.0f;
    limits_[2] = -1.0f;
    limits_[3] = 1.0f;
    lastView_ = Gear::Mat4{};
    collide_ = true;
    customKit_ = nullptr;
    customSkeleton_ = nullptr;
    customAction_ = -1;
    customTime_ = 0.0f;
    customInit();
}

void CAM_PlayableActorCamera::update(f32 dt) {
    // 0x10195AC0: the base's update (0x10190C40), then the water on the lens
    if (target_ && target_->puppet()) cameraUpdate(dt);
    waterScreenCheck();
}

void CAM_PlayableActorCamera::waterScreenCheck() {
    // 0x10195AC0's end: the target's puppet (+0x30 vt+0xC) deeper than 0 in water (+0x294; [I] the
    // test reads the depth alone, which the ray zeroes out of water) puts the view under it while
    // the camera's object is below the surface (the puppet's object's z + the depth, strictly);
    // that or the actor's water curtain (+0x310) on its change (+0x300): the actor's water screen
    // started (0x100E5130, immediate when under the water) or let fade (0x100E5270(0))
    if (!target_ || !target_->puppet() || !object) return;
    Puppet* p = target_->puppet();
    bool under = false;
    if (0.0f < p->waterDepth()) {
        const f32 surface = p->object->posGet().z + p->waterDepth();
        under = object->posGet().z < surface;
    }

    const bool on = target_->underWaterCurtain() || under;
    if (waterScreen_ == on) return;
    if (on)
        target_->waterScreenStart(under);
    else
        target_->waterScreenStop(false);
    waterScreen_ = on;
}

f32 CAM_PlayableActorCamera::shakeDuration(i32 action) const {
    // 0x10191ED0
    const auto& ai = *g_AIFunctionTable;
    return kit_ && ai.ACT_ActionExists(kit_, action) ? ai.ACT_ActionDurationGet(kit_, action, 0) : 0.0f;
}

void CAM_PlayableActorCamera::shakeAction(i32 action) {
    const auto& ai = *g_AIFunctionTable;

    // 0x100E34D0's 0x10191F30 / 0x10191DA0: only restart a different or finished action.
    if (!kit_ || (ai.ACT_CurGet(kit_) == action && !ai.ACT_CurFinished(kit_))) return;
    if (action == -1) action = 0;  // 0x10191FE0
    if (ai.ACT_ActionExists(kit_, action)) ai.ACT_CurSet(kit_, action, 0);  // 0x10191F80
}

void CAM_PlayableActorCamera::contextSet(i32 context) {
    // 0x101944A0
    CAM_BaseCamera::contextSet(context);
    if (context == 0) {
        mode_ = 1;
        prevMode_ = 1;
        return;
    }

    blend_ = 0;
    if (context == 1) {
        mode_ = 2;
        prevMode_ = 2;
    }

    flag1EC_ = true;
}

// CAM_PlayableActorCamera's collision (vt+0x48, 0x101945F0): for a third-person puppet, a sphere
// cast from the puppet toward the view puts the view in front of what's in between, and in mode 5
// a view blocked close to the puppet asks the custom camera for another action. docs/player.md,
// Camera, The third person's views.
#pragma clang fp contract(off)
namespace {

constexpr u32 kHeadBone = 0x07C159A2;        // the third person's head (the start in modes 0 to 3)
constexpr u32 kCustomTarget = 0x4D0FA0DC;    // the custom camera's target bone (mode 5's start)

// The row-vector product of a point in the puppet's object space: x X + y Y + z Z + T (the DLL's
// operand order)
Gear::Vec3 objectPoint(const Gear::Mat4& pm, Gear::Vec3 l) {
    const f32* r = pm.m;
    return {r[12] + ((r[4] * l.y + r[0] * l.x) + r[8] * l.z), r[13] + ((r[5] * l.y + r[1] * l.x) + r[9] * l.z),
            r[14] + ((r[6] * l.y + r[2] * l.x) + r[10] * l.z)};
}

}  // namespace

void CAM_PlayableActorCamera::viewAfter(Gear::Mat4& m, f32) {
    // 0x101945F0
    if (!collide_ || !target_) return;  // +0x238
    HumanPuppet* p = target_->puppet();  // the target's vt+0xC
    if (!p || p->kind() != 2) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    Gear::Mat4 pm;
    p->object->matrixGetM44(&pm);  // vt+0x3C
    if (camMode_ < 0) return;
    Gear::Vec3 start;
    if (camMode_ <= 3) {
        // The start: where the puppet's vertical (its feet up its Z, a metre) meets the plane
        // through the view across the view's Z (the last view's when the view hasn't moved),
        // else its head bone
        const Gear::Vec3 t{m.m[12], m.m[13], m.m[14]};
        Gear::Vec3 n{m.m[8], m.m[9], m.m[10]};
        const Gear::Vec3 lt{lastView_.m[12], lastView_.m[13], lastView_.m[14]};

        if (near3(t, lt, 1e-07f)) n = {lastView_.m[8], lastView_.m[9], lastView_.m[10]};  // 0x100AA3B0
        const Gear::Vec3 e{-n.x, -n.y, -n.z};
        Gear::Vec3 hit;
        if (linePlaneHit(&hit, {pm.m[12], pm.m[13], pm.m[14]}, {pm.m[8], pm.m[9], pm.m[10]}, t, e)) {
            start = hit;
        } else {
            const Gear::Mat4 h = mulRows(p->boneOrIdentity(kHeadBone), pm);  // 0x10273E90
            start = {h.m[12], h.m[13], h.m[14]};
        }
    } else if (camMode_ == 5) {
        // The custom camera's target bone, kept within the puppet's body: the segment from its
        // DYN's shape 0 up a metre (with an actor: to its shape 2 when it has one, then the point
        // nearest the actor's eye), the start pulled to 0.95 of shape 0's size from it
        if (!customSkeleton_ || !custom_) return;
        Gear::Mat4 c, s;
        custom_->matrixGetM44(&c);
        ai.SKL_OwnerGet(customSkeleton_, kCustomTarget, &s);
        s = mulRows(s, c);
        start = {s.m[12], s.m[13], s.m[14]};
        if (MDF* dyn = p->dyn()) {  // +0x1F8
            Gear::Vec3 l0;
            ai.DYN_ZDMLocalPosGet(dyn, 0, &l0);
            const Gear::Vec3 a = objectPoint(pm, l0);
            const f32 r = ai.DYN_ZDMSizeGet(dyn, 0);
            Gear::Vec3 b;

            if (Entity* actor = p->entity()) {  // +0xBC
                if (ai.DYN_ZDMTypeGet(dyn, 2) == -1) {
                    b = {pm.m[8] + a.x, pm.m[9] + a.y, pm.m[10] + a.z};
                } else {
                    Gear::Vec3 l2;
                    ai.DYN_ZDMLocalPosGet(dyn, 2, &l2);
                    b = objectPoint(pm, l2);
                }

                b = closestOnSegment(actor->eye(), a, b);  // vt+0x5C
            } else {
                b = {pm.m[8] + a.x, pm.m[9] + a.y, pm.m[10] + a.z};
            }

            const Gear::Vec3 q = closestOnSegment(start, a, b);
            const f32 dx = q.x - start.x, dy = q.y - start.y, dz = q.z - start.z;
            if (std::sqrt((dy * dy + dx * dx) + dz * dz) > r) {
                const f32 k = r * 0.95f;
                const f32 sx = start.x - q.x, sy = start.y - q.y, sz = start.z - q.z;
                const f32 inv = 1.0f / std::sqrt((sy * sy + sx * sx) + sz * sz);

                start = {sx * inv * k + q.x, sy * inv * k + q.y, sz * inv * k + q.z};
            }
        }
    } else {
        return;
    }

    // The cast: a 0.1 m sphere from the start to the view, the puppet's own bodies left out, the
    // query flags any 0x1047 and all 0x30000, one hit in world 0 (0x10062230, 0x10064DA0(1, 0))
    const Gear::Vec3 d{m.m[12] - start.x, m.m[13] - start.y, m.m[14] - start.z};
    if (std::fabs(d.x) <= 1e-07f && std::fabs(d.y) <= 1e-07f && std::fabs(d.z) <= 1e-07f) return;  // 0x10012A20
    physics::Interface& physics = *g_physics_Interface;
    physics::QueryParams* params = physics.queryParamsNew();
    physics::SphereSweep* sweep = physics.sphereSweepNew();

    sweep->set(0.1f, &start, &d);
    params->ignoreObject(p->object);
    params->queryMaskSet(0x1047, 0);     // +0x10 / +0x14
    params->queryAllMaskSet(0x30000, 0);  // +0x18 / +0x1C
    physics::World* world = physics.worldGet(0);
    sweep->commit();
    params->commit();
    physics::Result* result = physics.castSphereSweepWorld(0, world, sweep, 1, params);
    physics.queriesRun(0);
    if (result && result->countGet() != 0) {
        const physics::CastHit* hit = result->hitGet(0);  // 0x1003CB20(0)
        const f32 len = std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);
        if (hit && 1e-07f < std::fabs(len)) {
            // The view at the hit's distance along the cast
            const f32 inv = 1.0f / len;
            const Gear::Vec3 u{d.x * inv, d.y * inv, d.z * inv};
            const f32 dist = hit->distance;

            m.m[12] = u.x * dist + start.x;
            m.m[13] = u.y * dist + start.y;
            m.m[14] = u.z * dist + start.z;

            // Mode 5, blocked within 0.3 of the way after 2 s on an action and with another to go
            // to: the custom camera's pick (0x101936C0), played when it's another (ACT_CurSet)
            if (camMode_ == 5 && inv * dist < 0.3f && customTime_ > 2.0f && customActions_.size() > 1) {
                const i32 i = customPick();
                if (i != -1 && i != customAction_) {
                    // ZD_LOOT_TRACE: the loot camera swings to another of its actions (the front view among them)
                    loot_trace::line("custom camera: blocked within 0.3 of the way for %.1f s, action %d -> %d of %d",
                                     f64(customTime_), customAction_, i, int(customActions_.size()));
                    customAction_ = i;
                    ai.ACT_CurSet(customKit_, customActions_[size_t(i)], 0);
                    customTime_ = 0.0f;
                }
            }
        }
    }

    // 0x10062630
    if (result) physics.resultRelease(result);
    physics.queryParamsRelease(params);
    physics.sphereSweepRelease(sweep);
}

// CAM_PlayableActorCamera's custom camera (mode 5): m_CustomCam_Object (GPE_Camera.obj, in
// _kit_PC_character), a skeleton whose camera bone (0x9CC8DB4C) and target bone (0x4D0FA0DC) its
// actions (GPE_Camera.aci) move, put on an object (the backpack's: the actor's) and played the
// action whose view the puppet sees best. docs/player.md, Camera, The third person's views.
#pragma clang fp contract(off)
namespace {

constexpr u32 kCameraBone = 0x9CC8DB4C;
constexpr u32 kTargetBone = 0x4D0FA0DC;

}  // namespace

void CAM_PlayableActorCamera::customInit() {
    // 0x10195860's part: the object (+0x144, the reflection's reference) applied a rank before the
    // camera, its action kit (MDF 0xF, +0x258) and skeleton (MDF 6, +0x25C)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (!custom_ && customObjectKey_) custom_ = g_ai_EngineInterface->kitObjectGet(customObjectKey_);
    if (!custom_) return;
    ai.OBJ_ApplyRankSet(custom_, ai.OBJ_ApplyRankGet(object) - 1);
    customKit_ = ai.OBJ_MDFGet(custom_, 0xF, 0);
    customSkeleton_ = ai.OBJ_MDFGet(custom_, 6, 0);
}

void CAM_PlayableActorCamera::customSet(const CamModeParams& q) {
    // 0x10193060, mode 5: the object takes the block's object's transform (OBJ_RejoinAndOrient), then
    // the block's matrix in it, and follows it (OBJ_HieSetFather); the block's actions (+0x260),
    // the first played, or with more than one the pick's (0x101936C0)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (custom_) {
        ai.OBJ_RejoinAndOrient(custom_, q.object);
        Gear::Mat4 c;
        custom_->matrixGetM44(&c);
        c = mulRows(q.matrix, c);
        custom_->matrixSetM44(&c);  // OBJ_MatrixSetM44 (1108), the object's vt+0x40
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
    MDF* dyn = p->dyn();  // +0x1F8
    if (!dyn || !custom_) return -1;
    Gear::Mat4 c, pm;
    custom_->matrixGetM44(&c);
    p->object->matrixGetM44(&pm);
    const f32* P = pm.m;
    Gear::Vec3 l;
    ai.DYN_ZDMLocalPosGet(dyn, 0, &l);
    const Gear::Vec3 r0{(P[4] * l.y + P[0] * l.x) + P[8] * l.z, (P[5] * l.y + P[1] * l.x) + P[9] * l.z,
                        (P[6] * l.y + P[2] * l.x) + P[10] * l.z};
    Gear::Vec3 a{P[12] + r0.x, P[13] + r0.y, P[14] + r0.z};
    const f32 size = ai.DYN_ZDMSizeGet(dyn, 0);

    a = {P[8] * size + a.x, P[9] * size + a.y, P[10] * size + a.z};
    Gear::Vec3 b;
    if (Entity* actor = p->entity()) {  // +0xBC
        if (ai.DYN_ZDMTypeGet(dyn, 2) == -1) {
            b = {P[8] + a.x, P[9] + a.y, P[10] + a.z};
        } else {
            Gear::Vec3 l2;
            ai.DYN_ZDMLocalPosGet(dyn, 2, &l2);
            const Gear::Vec3 r2{(P[4] * l2.y + P[0] * l2.x) + P[8] * l2.z, (P[5] * l2.y + P[1] * l2.x) + P[9] * l2.z,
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
        physics::Ray* ray = nullptr;
        physics::QueryParams* params = nullptr;
        physics::Result* result = nullptr;
    };

    std::vector<Cast> casts(n);
    std::vector<f32> fractions(n, 0.0f);
    for (size_t i = 0; i < n; i++) {
        Cast& k = casts[i];
        k.params = physics.queryParamsNew();  // vt+0xF4
        k.ray = physics.rayNew();             // vt+0xBC
        const i64 act = customActions_[i];
        const f32 d = ai.ACT_ActionDurationGet(customKit_, act, 0);
        Gear::Mat4 cam, tgt;

        ai.ACT_ActionItemBonePosGet(customKit_, act, 0, d, kCameraBone, &cam);
        ai.ACT_ActionItemBonePosGet(customKit_, act, 0, d, kTargetBone, &tgt);
        cam = mulRows(cam, c);
        tgt = mulRows(tgt, c);
        const Gear::Vec3 camPos{cam.m[12], cam.m[13], cam.m[14]};
        Gear::Vec3 t{tgt.m[12], tgt.m[13], tgt.m[14]};
        const Gear::Vec3 q = projectOnLine(t, a, b);  // 0x10300F50
        const f32 dx = q.x - t.x, dy = q.y - t.y, dz = q.z - t.z;

        if (size < std::sqrt((dy * dy + dx * dx) + dz * dz)) {
            const f32 sx = t.x - q.x, sy = t.y - q.y, sz = t.z - q.z;
            const f32 inv = 1.0f / std::sqrt((sy * sy + sx * sx) + sz * sz);
            const f32 kk = size * 0.95f;

            t = {sx * inv * kk + q.x, sy * inv * kk + q.y, sz * inv * kk + q.z};
        }

        const Gear::Vec3 dir{camPos.x - t.x, camPos.y - t.y, camPos.z - t.z};
        k.ray->set(&t, &dir);
        k.params->queryMaskSet(0x1047, 0);  // +0x10 / +0x14
        k.params->ignoreObject(p->object);
        physics::World* world = physics.worldGet(0);
        k.ray->commit();
        k.params->commit();
        k.result = physics.castRayWorld(2, world, k.ray, 1, k.params);
    }

    physics.queriesRun(2);  // vt+0xFC(2)
    i32 best = -1, clear = 0;
    f32 bestF = 0.0f;
    for (size_t i = 0; i < n; i++) {
        const Cast& k = casts[i];
        if (!k.result || k.result->countGet() == 0) {
            clear++;
            best = -1;
            bestF = -1.0f;
            fractions[i] = -1.0f;
        } else {
            const physics::CastHit* h = k.result->hitGet(0);
            const f32 f = (h ? h->distance : 0.0f) / k.ray->lengthGet();  // +0x34 / the ray's +0x1C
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
        if (k.result) physics.resultRelease(k.result);
        physics.queryParamsRelease(k.params);
        physics.rayRelease(k.ray);
    }

    return pick;
}

// CAM_PlayableActorCamera's modes: the requests, the switches the view makes from them, the view
// relative to the puppet and the death's flag. docs/player.md, Camera, The modes.
namespace {

// The action signal lists the view reads on the puppet's action (vt+0x64): 9000 asks for mode 2
// (request 3), 9001 for the first person
constexpr i64 kSignalThirdPerson = 9000, kSignalFirstPerson = 9001;

}  // namespace

void CAM_PlayableActorCamera::globalFrameSet(const Gear::Mat4& frame, bool setPosition) {
    // 0x10194570 -> 0x102FF000.
    globalAngle_ = matrixAngles(frame);
    if (setPosition && target_ && target_->puppet())
        m_Global_Offset = Gear::Vec3{frame.m[12], frame.m[13], frame.m[14]} - target_->puppet()->object->posGet();
}

void CAM_PlayableActorCamera::firstPersonRequest(bool noBlend) {
    // 0x101935F0
    request_ = 1;
    requestNoBlend_ = noBlend;
}

void CAM_PlayableActorCamera::thirdPersonRequest(i32 camMode) {
    // 0x10193630
    request_ = 2;
    request3_.camMode = camMode;
    requestNoBlend_ = false;
}

void CAM_PlayableActorCamera::thirdPersonRequest(const CamModeParams& params) {
    // 0x10193610 (0x10192EA0: the parameters copied)
    request_ = 3;
    request3_ = params;
}

void CAM_PlayableActorCamera::view(Gear::Mat4& m, f32 dt) {
    // vt+0x44 (0x10194DE0; the base's 0x10272340 does nothing). The view kept (+0x1F8)
    lastView_ = m;
    HumanPuppet* p = target_->puppet();  // the target's vt+0xC
    if (!p) return;

    // The puppet's action's signals: 9000 a request 3 (0x100F46A0's parameters with the mode 0,
    // the times 0 and −1, no focal), else 9001 a request 1 that blends back unless
    // m_ThirdToFirstBlendTime is 0
    if (p->signalNow(kSignalThirdPerson)) {
        CamModeParams q;
        q.camMode = 0;
        q.firstToThirdTime = 0.0f;
        q.thirdToFirstTime = -1.0f;
        q.focal = -1.0f;
        q.flag2C = true;
        q.flag2D = false;
        q.collide = true;
        request_ = 3;
        request3_ = q;
    } else if (p->signalNow(kSignalFirstPerson)) {
        request_ = 1;
        requestNoBlend_ = 1e-07f <= m_ThirdToFirstBlendTime;
    }

    switch (request_) {
        case 1:
            firstPersonSet(requestNoBlend_);
            break;
        case 2:
            thirdPersonSet(request3_.camMode);
            break;
        case 3:
            thirdPersonSet(request3_);
            break;
        default:
            break;
    }

    request_ = 0;

    // The view in the puppet's frame (0x1005F560, 0x10012790): the first person's kept in +0x164;
    // a third-person puppet's (kind 2) first moved by m_CamMode (thirdView), kept in +0x1A4
    Gear::Mat4 pm;
    p->object->matrixGetM44(&pm);  // vt+0x3C
    const Gear::Mat4 inv = inverseRows(pm);
    if (p->kind() == 1) {
        relFirst_ = mulRows(m, inv);
    } else if (p->kind() == 2) {
        thirdView(m, *p, pm, dt);
        relThird_ = mulRows(m, inv);
    }

    // The mode's change: at once when there's no blend (back in the first person: the view from
    // +0x164 again, m_CamMode 0, +0x2C cleared); during a blend, +0x40 is the first person's view
    // through the puppet's matrix (toward mode 2) or +0x1A4's (back; the identity in the first
    // person, so the puppet's own matrix), and the change completes the frame after the blend has
    // run out. With no way-back time the two swap, so the blend's factor 0 lands on the view
    if (mode_ == prevMode_) return;
    if (blend_ == 0.0f) {
        if (mode_ == 1) {
            m = mulRows(relFirst_, pm);
            lastView_ = m;
            camMode_ = 0;
            CAM_BaseCamera::contextSet(0);  // 0x10190A00
            flag1EC_ = false;
        }

        prevMode_ = mode_;
        return;
    }

    if (mode_ == 2) {
        blendFrom_ = mulRows(relFirst_, pm);
        return;
    }

    if (mode_ == 1) {
        blendFrom_ = mulRows(relThird_, pm);
        m = mulRows(relFirst_, pm);
        if (blendTime_ < 1e-07f) {
            const Gear::Mat4 s = blendFrom_;
            blendFrom_ = m;
            m = s;
        }

        lastView_ = m;
        if (flag1EC_) {
            CAM_BaseCamera::contextSet(0);  // 0x10190A00
            flag1EC_ = false;
        }
    }
}

void CAM_PlayableActorCamera::firstPersonSet(bool noBlend) {
    // 0x10192FE0: from the identity back to the focal kept at the switch (+0x23C) over
    // m_ThirdToFirstBlendTime, by m_ThirdToFirstBlendFactor
    if (mode_ == 1) return;
    blendStart(Gear::Mat4{}, m_ThirdToFirstBlendTime, savedFocal_, m_ThirdToFirstBlendFactor);
    mode_ = 1;
    prevMode_ = 2;
    flag1EC_ = !noBlend;
    flag1ED_ = false;
}

void CAM_PlayableActorCamera::thirdPersonSet(i32 camMode) {
    // 0x101934B0: the focal kept for the way back; the mode's focal (none for 4 and the others),
    // the lag cleared for 0, 3 and 4; the data's blend times; the blend toward the mode's focal over
    // m_FirstToThirdBlendTime, by m_FirstToThirdBlendFactor
    if (mode_ == 2) return;
    savedFocal_ = focaleCurrent;
    f32 f = -1.0f;
    bool lag = false;

    switch (camMode) {
        case 0:
            f = m_Attached_To_Bone_Focale;
            lag = true;
            break;
        case 1:
            f = m_Look_To_Aim_Focale;
            break;
        case 2:
            f = m_Local_Offset_Focale;
            break;
        case 3:
            f = m_Global_Offset_Focale;
            lag = true;
            break;
        case 4:
            lag = true;
            break;
        default:
            break;
    }

    if (lag) lag_[0] = lag_[1] = 0.0f;  // DAT_1039A3BC, DAT_1039A3C0
    m_ThirdToFirstBlendTime = thirdToFirstTime0_;
    m_FirstToThirdBlendTime = firstToThirdTime0_;
    blendStart(Gear::Mat4{}, firstToThirdTime0_, f, m_FirstToThirdBlendFactor);
    mode_ = 2;
    prevMode_ = 1;
    flag1EC_ = false;
    flag1ED_ = false;
    collide_ = true;
    CAM_BaseCamera::contextSet(1);  // 0x10190A00
    camMode_ = camMode;
    thirdPersonEnd();
}

void CAM_PlayableActorCamera::thirdPersonSet(const CamModeParams& q) {
    // 0x10193060: the same with the parameters' times, focal, offsets and flags
    if (mode_ == 2) return;
    savedFocal_ = focaleCurrent;
    f32 f = q.focal;

    if (f < 0.0f) {
        switch (q.camMode) {
            case 0:
                f = m_Attached_To_Bone_Focale;
                break;
            case 1:
                f = m_Look_To_Aim_Focale;
                break;
            case 2:
                f = m_Local_Offset_Focale;
                break;
            case 3:
                f = m_Global_Offset_Focale;
                break;
            case 4:
                f = m_Attached_To_Object_Focale;
                break;
            case 5:
                f = m_CustomCam_Focale;
                break;
            default:
                break;
        }
    }

    m_FirstToThirdBlendTime = q.firstToThirdTime < 0.0f ? firstToThirdTime0_ : q.firstToThirdTime;
    m_ThirdToFirstBlendTime = q.thirdToFirstTime < 0.0f ? thirdToFirstTime0_ : q.thirdToFirstTime;
    camMode_ = q.camMode;
    bool lag = false;

    switch (q.camMode) {
        case 0:
            m_Attached_To_Bone_Offset = q.offset;
            lag = true;
            break;
        case 1:
            m_Look_To_Aim_Offset = q.offset;
            break;
        case 2:
            m_Local_Offset = q.offset;
            localAngle_ = q.angle;
            break;
        case 3:
            m_Global_Offset = q.offset;
            globalAngle_ = q.angle;
            lag = true;
            break;
        case 4:
            followed_ = q.object;
            lag = true;
            break;  // 0x1000B810 on +0x138
        case 5:
            customSet(q);
            lag = true;
            break;
        default:
            break;
    }

    if (lag) lag_[0] = lag_[1] = 0.0f;
    blendStart(Gear::Mat4{}, m_FirstToThirdBlendTime, f, m_FirstToThirdBlendFactor);
    mode_ = 2;
    prevMode_ = 1;
    flag1EC_ = !q.flag2C;
    flag1ED_ = q.flag2D;
    collide_ = q.collide;
    CAM_BaseCamera::contextSet(1);  // 0x10190A00
    thirdPersonEnd();
}

void CAM_PlayableActorCamera::thirdPersonEnd() {
    // The target's puppet's actor's (vt+0xAC -> vt+0x12C) m_Rumble_Decorpo (+0xB28) to the pads'
    // rumble (0x10194510: the AI manager's +0x90, 0x102BE6B0).
    if (target_) target_->rumbleDecorpo();
}

void CAM_PlayableActorCamera::deadSet(bool dead) {
    // 0x10191E10. When it becomes set, unless the game flags' bit 6 ([DAT_10379E8C+0x10CC]+0x84,
    // multiplayer): the players list's sound helper (+0x11A4, on m_LoadingSoundBank) plays its item
    // 10 (0x1003A180(10, 0, 0, 0, 0, −1, 0)), and the music 0x29 (Mus_Endure_SafeHouse_Outro.set)
    // is asked for (0x102BBA80 on the AI manager's +0x88: priority 4000, 4000, at the zero vector
    // DAT_1039A3B0). In the Nightmare (the game flow's map +0xA8 at 0x68) only the music, 0x41
    // (Mus_Escape_Nightmare_Part2_Outro.set). [I] Without a game flow the flags are taken as clear
    if (dead_ == dead) return;
    dead_ = dead;
    if (!dead_) return;
    const GameFlow* gf = GameFlow::instance();
    if (gf && (gf->flags() & GameFlow::kFlagMultiplayer)) return;
    i32 music = 0x29;
    if (gf && gf->mapId() == 0x68) {
        music = 0x41;
    } else if (PlayerManager* pm = PlayerManager::instance()) {
        pm->loadingSounds().playItem(10, false, nullptr, 0, false, i64(0xFFFFFFFFu));
    }

    if (MusicManager* mm = MusicManager::instance()) mm->play(music, 4000, 4000, Gear::Vec3{});
}

// CAM_PlayableActorCamera's third-person views: 0x10194DE0's part for a puppet of kind 2, the view
// m_CamMode makes from the puppet's head frame (CamBox) and object, and the lag the pad's look
// gives it. docs/player.md, Camera, The third person's views.
#pragma clang fp contract(off)
namespace {

// 0x10300440: the rows X, Y, Z set (their w 0), the translation kept, m[15] 1
void rotationSet(Gear::Mat4& m, const Gear::Vec3 rows[3]) {
    for (int k = 0; k < 3; k++) {
        m.m[4 * k] = rows[k].x;
        m.m[4 * k + 1] = rows[k].y;
        m.m[4 * k + 2] = rows[k].z;
        m.m[4 * k + 3] = 0.0f;
    }

    m.m[15] = 1.0f;
}

}  // namespace

void CAM_PlayableActorCamera::thirdView(Gear::Mat4& m, HumanPuppet& p, const Gear::Mat4& pm, f32 dt) {
    // 0x10194DE0 (kind 2), by m_CamMode (+0xD4). `m` is the head frame (vt+0x15C, CamBox), `pm` the
    // puppet object's matrix
    switch (camMode_) {
        case 0: {
            // Attached to the bone: the head frame, the way back's start (+0x1A4 through the puppet)
            // on the frame the first person comes back with +0x1EC; the lag
            if (mode_ != prevMode_ && mode_ == 1 && flag1EC_) m = mulRows(relThird_, pm);
            lastView_ = m;  // 0x10044650
            lagApply(m, p, dt);

            break;
        }
        case 1: {
            // Look to aim: the frame of the look and its up (vt+0xFC, vt+0x100; 0x102FF6F0), placed
            // at the object's position moved by m_Look_To_Aim_Offset along the frame's X, the
            // object's sight turned 0.9 of the way to the look, and the object's Z (no lag)
            const Gear::Vec3 look = p.look();
            const Gear::Vec3 up = p.lookUp();
            Gear::Vec3 rows[3];

            frameRows(look, up, rows);
            rotationSet(m, rows);
            const Gear::Vec3 sight = vecSlerp(p.object->sightGet(), look, 0.9f, true);  // 0x103006B0
            (void)vecSlerp(p.object->bankingGet(), up, 0.9f, true);  // (its result isn't read)
            const Gear::Vec3 z = p.object->bankingGet();  // vt+0x34
            const Gear::Vec3 pos = p.object->posGet();    // vt+0x18
            const Gear::Vec3 o = m_Look_To_Aim_Offset;
            const Gear::Vec3 x = rows[0];

            m.m[12] = z.x * o.z + ((x.x * o.x + pos.x) + sight.x * o.y);
            m.m[13] = z.y * o.z + ((pos.y + x.y * o.x) + sight.y * o.y);
            m.m[14] = z.z * o.z + ((pos.z + x.z * o.x) + sight.z * o.y);
            break;
        }
        case 2: {
            // A local offset: m_Local_Angle's rotation (0x102FF2B0) through the object's matrix, the
            // position moved by m_Local_Offset along the result's axes (no lag)
            m = mulRows(eulerRotation(localAngle_), pm);
            const Gear::Vec3 o = m_Local_Offset;
            const f32* r = m.m;
            const f32 tx = r[8] * o.z + (o.x * r[0] + r[4] * o.y);
            const f32 ty = r[9] * o.z + (r[1] * o.x + r[5] * o.y);
            const f32 tz = r[10] * o.z + (r[2] * o.x + r[6] * o.y);

            m.m[12] = tx + m.m[12];
            m.m[13] = m.m[13] + ty;
            m.m[14] = m.m[14] + tz;
            break;
        }
        case 3: {
            // A global offset: the object's position moved by m_Global_Offset, m_Global_Angle's
            // rotation; the lag
            const Gear::Vec3 t{m_Global_Offset.x + pm.m[12], m_Global_Offset.y + pm.m[13],
                               m_Global_Offset.z + pm.m[14]};
            m = eulerRotation(globalAngle_);
            m.m[12] = t.x;
            m.m[13] = t.y;
            m.m[14] = t.z;
            lastView_ = m;
            lagApply(m, p, dt);

            break;
        }
        case 4: {
            // Attached to an object (+0x138, while it's there: 0x100247C0): its matrix; the lag
            if (followed_) followed_->matrixGetM44(&m);
            lastView_ = m;
            lagApply(m, p, dt);

            break;
        }
        case 5: {
            // The custom camera: its skeleton's camera bone (0x9CC8DB4C) through its object's
            // matrix; the lag; its time
            if (customSkeleton_ && custom_) {
                Gear::Mat4 c;
                custom_->matrixGetM44(&c);
                g_AIFunctionTable->SKL_OwnerGet(customSkeleton_, 0x9CC8DB4C, &m);
                m = mulRows(m, c);
            }

            lastView_ = m;
            lagApply(m, p, dt);
            customTime_ = customTime_ + dt;
            break;
        }
        default:
            break;
    }
}

void CAM_PlayableActorCamera::lagApply(Gear::Mat4& m, HumanPuppet& p, f32 dt) {
    // 0x10194DE0's lag: with +0x1ED the puppet's actor's (+0xBC -> vt+0xAC -> vt+0x12C) pad look
    // (+0xC24, +0xC28), else none (DAT_1039A3B0); each side scaled by its limit (+0x154 left,
    // +0x158 right, +0x15C down, +0x160 up: a negative input by its absolute value)
    f32 x = 0.0f, y = 0.0f;
    if (flag1ED_)
        if (const auto* a = dynamic_cast<const PlayableActor*>(p.entity())) {
            const Gear::Vec3 in = a->rawLook();
            x = in.x;
            y = in.y;
        }
    x = x < 0.0f ? std::fabs(x) * limits_[0] : limits_[1] * x;
    y = y < 0.0f ? std::fabs(y) * limits_[2] : limits_[3] * y;
    const f32 k = dt * 3.3f;
    lag_[0] = (x * -1.0f - lag_[0]) * k + lag_[0];  // +0x1F0
    lag_[1] = (y - lag_[1]) * k + lag_[1];          // +0x1F4
    rotateWorldZ(m, lag_[0]);  // 0x10195BE0
    rotateLocalX(m, lag_[1]);  // 0x10024A40
}

}  // namespace Rabbids
