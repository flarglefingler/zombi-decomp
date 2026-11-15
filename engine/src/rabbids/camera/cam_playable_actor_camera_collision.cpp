// CAM_PlayableActorCamera's collision (vt+0x48, 0x101945F0): for a third-person puppet, a sphere
// cast from the puppet toward the view puts the view in front of what's in between, and in mode 5
// a view blocked close to the puppet asks the custom camera for another action. docs/player.md,
// Camera, The third person's views.
#include "rabbids/camera/cam_playable_actor_camera.h"

#include <cmath>

#include "abi/physics.h"
#include "rabbids/entity/entity.h"
#include "rabbids/gpe/loot/loot_trace.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/puppet/human_puppet.h"
#include "rabbids/vector.h"

#pragma clang fp contract(off)

namespace rabbids {

namespace {

constexpr u32 kHeadBone = 0x07C159A2;        // the third person's head (the start in modes 0 to 3)
constexpr u32 kCustomTarget = 0x4D0FA0DC;    // the custom camera's target bone (mode 5's start)

// The row-vector product of a point in the puppet's object space: x X + y Y + z Z + T (the DLL's
// operand order)
core::Vec3 objectPoint(const core::Mat4& pm, core::Vec3 l) {
    const f32* r = pm.m;
    return {r[12] + ((r[4] * l.y + r[0] * l.x) + r[8] * l.z), r[13] + ((r[5] * l.y + r[1] * l.x) + r[9] * l.z),
            r[14] + ((r[6] * l.y + r[2] * l.x) + r[10] * l.z)};
}

}  // namespace

void CAM_PlayableActorCamera::viewAfter(core::Mat4& m, f32) {
    // 0x101945F0
    if (!collide_ || !target_) return;  // +0x238
    HumanPuppet* p = target_->puppet();  // the target's vt+0xC
    if (!p || p->kind() != 2) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    core::Mat4 pm;
    p->object->zd_MatrixGetM44(&pm);  // vt+0x3C
    if (camMode_ < 0) return;
    core::Vec3 start;
    if (camMode_ <= 3) {
        // The start: where the puppet's vertical (its feet up its Z, a metre) meets the plane
        // through the view across the view's Z (the last view's when the view hasn't moved),
        // else its head bone
        const core::Vec3 t{m.m[12], m.m[13], m.m[14]};
        core::Vec3 n{m.m[8], m.m[9], m.m[10]};
        const core::Vec3 lt{lastView_.m[12], lastView_.m[13], lastView_.m[14]};

        if (near3(t, lt, 1e-07f)) n = {lastView_.m[8], lastView_.m[9], lastView_.m[10]};  // 0x100AA3B0
        const core::Vec3 e{-n.x, -n.y, -n.z};
        core::Vec3 hit;
        if (linePlaneHit(&hit, {pm.m[12], pm.m[13], pm.m[14]}, {pm.m[8], pm.m[9], pm.m[10]}, t, e)) {
            start = hit;
        } else {
            const core::Mat4 h = mulRows(p->boneOrIdentity(kHeadBone), pm);  // 0x10273E90
            start = {h.m[12], h.m[13], h.m[14]};
        }
    } else if (camMode_ == 5) {
        // The custom camera's target bone, kept within the puppet's body: the segment from its
        // DYN's shape 0 up a metre (with an actor: to its shape 2 when it has one, then the point
        // nearest the actor's eye), the start pulled to 0.95 of shape 0's size from it
        if (!customSkeleton_ || !custom_) return;
        core::Mat4 c, s;
        custom_->zd_MatrixGetM44(&c);
        ai.SKL_OwnerGet(customSkeleton_, kCustomTarget, &s);
        s = mulRows(s, c);
        start = {s.m[12], s.m[13], s.m[14]};
        if (zd_MDF* dyn = p->dyn()) {  // +0x1F8
            core::Vec3 l0;
            ai.DYN_ZDMLocalPosGet(dyn, 0, &l0);
            const core::Vec3 a = objectPoint(pm, l0);
            const f32 r = ai.DYN_ZDMSizeGet(dyn, 0);
            core::Vec3 b;

            if (Entity* actor = p->entity()) {  // +0xBC
                if (ai.DYN_ZDMTypeGet(dyn, 2) == -1) {
                    b = {pm.m[8] + a.x, pm.m[9] + a.y, pm.m[10] + a.z};
                } else {
                    core::Vec3 l2;
                    ai.DYN_ZDMLocalPosGet(dyn, 2, &l2);
                    b = objectPoint(pm, l2);
                }

                b = closestOnSegment(actor->eye(), a, b);  // vt+0x5C
            } else {
                b = {pm.m[8] + a.x, pm.m[9] + a.y, pm.m[10] + a.z};
            }

            const core::Vec3 q = closestOnSegment(start, a, b);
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
    const core::Vec3 d{m.m[12] - start.x, m.m[13] - start.y, m.m[14] - start.z};
    if (std::fabs(d.x) <= 1e-07f && std::fabs(d.y) <= 1e-07f && std::fabs(d.z) <= 1e-07f) return;  // 0x10012A20
    physics::Interface& physics = *g_physics_Interface;
    physics::zd_QueryParams* params = physics.zd_QueryParamsNew();
    physics::zd_SphereSweep* sweep = physics.zd_SphereSweepNew();

    sweep->zd_Set(0.1f, &start, &d);
    params->zd_IgnoreObject(p->object);
    params->zd_QueryMaskSet(0x1047, 0);     // +0x10 / +0x14
    params->zd_QueryAllMaskSet(0x30000, 0);  // +0x18 / +0x1C
    physics::zd_World* world = physics.zd_WorldGet(0);
    sweep->zd_Commit();
    params->zd_Commit();
    physics::zd_Result* result = physics.zd_CastSphereSweepWorld(0, world, sweep, 1, params);
    physics.zd_QueriesRun(0);
    if (result && result->zd_CountGet() != 0) {
        const physics::zd_CastHit* hit = result->zd_HitGet(0);  // 0x1003CB20(0)
        const f32 len = std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);
        if (hit && 1e-07f < std::fabs(len)) {
            // The view at the hit's distance along the cast
            const f32 inv = 1.0f / len;
            const core::Vec3 u{d.x * inv, d.y * inv, d.z * inv};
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
    if (result) physics.zd_ResultRelease(result);
    physics.zd_QueryParamsRelease(params);
    physics.zd_SphereSweepRelease(sweep);
}

}  // namespace rabbids
