#include "rabbids/behaviours/player/behaviour_paired_player.h"

#include <cmath>

#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/entity/entity_command.h"
#include "rabbids/interfaces.h"
#include "rabbids/puppet/steering.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/puppet/soft_col.h"

namespace rabbids {

namespace {

bool letsGo(i32 g, bool& cameraBack) {
    // 0x100F9B20's two sets: the first also puts the camera back to its mode 1 (0x101935F0(0) on
    // the actor's +0xBC4)
    switch (g) {
        case 0x200003:
        case 0x200004:
        case 0x200008:
        case 0x200007:
        case 0x20000C:
        case 0x20001B:
        case 0x20000E:
        case 0x200049:
        case 0x20000D:
            cameraBack = true;
            return true;
        case 0x20000B:
        case 0x200014:
        case 0x200015:
        case 0x200047:
        case 0x200024:
        case 0x200029:
        case 0x20002C:
        case 0x20002A:
        case 0x20002D:
        case 0x200030:
        case 0x200031:
        case 0x200034:
        case 0x200035:
        case 0x200038:
        case 0x200039:
        case 0x20004C:
        case 0x20004D:
        case 0x200042:
        case 0x200043:
            return true;
        default:
            return false;
    }
}

}  // namespace

void zd_BehaviourPairedPlayer::enter(bool) {
    // 0x100F7E40: the puppet (+0xBC, vt+0x94(0)), its soft collision (vt+0xE0)
    Puppet* p = owner_->puppet();
    if (sharedLib::SoftCol* s = p ? p->softColGet() : nullptr) s->excludedSet(6, 0);
}

i32 zd_BehaviourPairedPlayer::update(f32, bool abort) {
    // 0x10101880
    return pairedUpdate(abort, true, &placeThunk);
}

void zd_BehaviourPairedPlayer::place() {
    // 0x101061E0
#pragma clang fp contract(off)
    Puppet* p = owner_->puppet();
    if (!p) return;
    core::Mat4 before;
    const core::Mat4 m = placement(before);
    const core::Vec3 from{before.m[12], before.m[13], before.m[14]};
    core::Vec3 pos{m.m[12], m.m[13], m.m[14]};

    if (1e-07f < std::fabs(pos.x - from.x) || 1e-07f < std::fabs(pos.y - from.y) ||
        1e-07f < std::fabs(pos.z - from.z)) {
        physics::Interface& physics = *g_physics_Interface;
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        struct Cast {
            physics::zd_Ray* ray = nullptr;
            physics::zd_QueryParams* params = nullptr;
            physics::zd_Result* result = nullptr;
            f32 size = -1.0f;
        } casts[3];
        for (int i = 2; i >= 0; i--) {
            casts[2 - i].params = physics.zd_QueryParamsNew();  // vt+0xF4
            casts[2 - i].ray = physics.zd_RayNew();             // vt+0xBC
        }

        zd_MDF* dyn = p->dyn();  // +0x1F8
        const std::vector<zd_OBJ*> ignored = p->unColList();  // a copy of +0x254 (0x10041F60)
        const f32* M = before.m;
        const f32* N = m.m;

        for (int i = 0; i < 3; i++) {
            Cast& c = casts[i];
            c.size = -1.0f;
            if (ai.DYN_ZDMTypeGet(dyn, i) == -1) continue;
            if ((ai.DYN_ZDMFlagsGet(dyn, i) & 2) != 0) continue;
            core::Vec3 l;
            ai.DYN_ZDMLocalPosGet(dyn, i, &l);

            // The shape's centre before (the old matrix) and after (the new one)
            const core::Vec3 w0{(M[4] * l.y + M[0] * l.x) + M[8] * l.z, (M[5] * l.y + M[1] * l.x) + M[9] * l.z,
                                (M[6] * l.y + M[2] * l.x) + M[10] * l.z};
            const core::Vec3 a{M[12] + w0.x, M[13] + w0.y, M[14] + w0.z};
            const core::Vec3 w1{(N[4] * l.y + N[0] * l.x) + N[8] * l.z, (N[5] * l.y + N[1] * l.x) + N[9] * l.z,
                                (N[6] * l.y + N[2] * l.x) + N[10] * l.z};
            core::Vec3 d{(pos.x + w1.x) - a.x, (pos.y + w1.y) - a.y, (pos.z + w1.z) - a.z};

            if (!(1e-07f < std::fabs(d.x)) && !(1e-07f < std::fabs(d.y)) && !(1e-07f < std::fabs(d.z))) continue;

            // 0x10011710: normalised in place, its length returned
            const f32 len = std::sqrt((d.x * d.x + d.y * d.y) + d.z * d.z);
            if (0.0f < len) {
                const f32 inv = 1.0f / len;
                d = {inv * d.x, inv * d.y, inv * d.z};
            }

            const f32 size = ai.DYN_ZDMSizeGet(dyn, i);
            c.size = size;
            const f32 k = size + len;
            d = {d.x * k, d.y * k, d.z * k};
            c.ray->zd_Set(&a, &d);                  // vt+8
            c.params->zd_QueryMaskSet(0x1002, 0);   // +0x10, +0x14
            for (zd_OBJ* o : ignored) c.params->zd_IgnoreObject(o);  // vt+0xC
            physics::zd_World* world = physics.zd_WorldGet(0);  // vt+0x1C
            c.ray->zd_Commit();                     // vt+0x10
            c.params->zd_Commit();                  // vt+8
            if (c.result) physics.zd_ResultRelease(c.result);
            c.result = physics.zd_CastRayWorld(2, world, c.ray, 1, c.params);  // vt+0x84
        }

        physics.zd_QueriesRun(2);  // vt+0xFC
        f32 share = 1.0f;
        for (int i = 0; i < 3; i++) {
            const Cast& c = casts[i];
            if (!(c.size > 0.0f) || !c.result || c.result->zd_CountGet() == 0) continue;
            f32 h = 0.0f;
            const physics::zd_CastHit* hit = c.result->zd_HitGet(0);
            if (hit && hit->distance > c.size) h = hit->distance / c.ray->zd_LengthGet();  // the ray's +0x1C
            if (share > h) share = h;
        }

        f32 s = 0.0f <= share ? share : 0.0f;
        if (1.0f - share < 0.0f) s = 1.0f;
        pos = {(pos.x - from.x) * s + from.x, (pos.y - from.y) * s + from.y, (pos.z - from.z) * s + from.z};
        for (int i = 2; i >= 0; i--) {
            Cast& c = casts[i];
            if (c.result) physics.zd_ResultRelease(c.result);   // vt+0xB8
            if (c.params) physics.zd_QueryParamsRelease(c.params);  // vt+0xF8
            if (c.ray) physics.zd_RayRelease(c.ray);             // vt+0xC0
        }
    }

    SteeringTarget t;  // (0x100909D0's defaults)
    t.pos = pos;
    t.dir = {m.m[4], m.m[5], m.m[6]};
    t.up = {m.m[8], m.m[9], m.m[10]};
    t.look = t.dir;
    p->place(t);  // vt+0xD8
}

void zd_BehaviourPairedPlayer::exit(bool) {
    // 0x100F9B20 (the puppet's object matrix it reads first goes unused)
    owner_->followModeSet(0);  // +0x1A4
    Puppet* pd = owner_->puppet();
    if (pd) pd->updateDelegateSet(nullptr, nullptr);  // +0x220, +0x228
    bool cameraBack = false;
    const bool release = letsGo(generic_, cameraBack);
    auto* pa = dynamic_cast<PlayableActor*>(owner_);  // vt+0x12C
    Puppet* p = owner_->puppet();
    const bool raise = 0.0f < owner_->health() && !(pa && pa->inCrouchArea()) && !(p && p->zd_InDeepWater());
    auto* partner = dynamic_cast<Actor*>(zd_EntityOfRef(partner_));  // 0x10090330

    // (the puppet's update delegates cleared above) The first set: the camera back to the first
    // person (vt+0x12C -> +0xBC4, 0x101935F0(0))
    if (cameraBack && pa && pa->camera()) pa->camera()->firstPersonRequest(false);
    sharedLib::SoftCol* s = p ? p->softColGet() : nullptr;
    if (release || !partner || partner->health() <= 0.0f) {
        if (s) s->excludedSet(0, 6);
        if (pa && raise) pa->raiseWeapon(true);  // 0x100E5870(1)
        if (pa) pa->grabLetGo();
    }

    if (s) s->excludedSet(0, 6);
}

}  // namespace rabbids
