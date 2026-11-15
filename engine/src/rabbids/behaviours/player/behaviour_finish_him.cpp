#include "rabbids/behaviours/player/behaviour_finish_him.h"

#include <cmath>

#include "rabbids/managers/ai_manager.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/class_registration.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/gpe/interactive_objects_manager.h"
#include "rabbids/gpe/interactive_template.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/player/playable_actor/playable_actor.h"

#pragma clang fp contract(off)

namespace rabbids {

namespace {
constexpr u32 kSnapBox1 = 0x9BD6CFAB;
constexpr i32 kFinishHim = 0x1000003;
const core::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

core::Vec3 translation(const core::Mat4& m) { return {m.m[12], m.m[13], m.m[14]}; }
}  // namespace

void zd_BehaviourFinishHim::templateSet(InteractiveTemplate* t) {
    // 0x100E2770
    template_ = t;
    objectRef_ = t ? g_AIFunctionTable->OBJ_ObjRefGet(t->object) : nullptr;
    viewMode_ = false;
}

void zd_BehaviourFinishHim::enter(bool) {
    // 0x100F7A40
    if (!template_ || !objectRef_ || !g_AIFunctionTable->SCR_ObjRefResolve(objectRef_)) return;
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    a.interactionsAllow(template_->canUseInteractiveTemp());  // +0xF60 = the template's +0x36
    if (!viewMode_) {
        viewMode_ = true;
        if (p) p->viewModeSet(2, 0.2f);  // vt+0x1C8
    }

    template_->use(a.player());  // vt+0xC8 (+0x328)
    const i32 generic = template_->genericAction();  // vt+0xB0
    if (p) {
        p->playGenericAction(generic, false, false, 0);  // the actor's 0x1025BF90
        p->softColGet()->excludedSet(6, 0);                  // vt+0xE0 -> 0x100130C0
    }

    a.followModeSet(2);  // +0x1A4
}

i32 zd_BehaviourFinishHim::update(f32 dt, bool abort) {
    // 0x100FF360
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const AIManager* am = AIManager::instance();
    const InteractiveObjectsManager* m = am ? am->interactiveObjects() : nullptr;

    if (!template_ || !objectRef_ || !ai.SCR_ObjRefResolve(objectRef_) || !m || !m->registered(template_))
        return kAborted;  // (0x102B5260 on the manager's +0x104 list)
    PlayableActor& a = *actor_;
    HumanPuppet* pp = a.puppet();
    if (pp) pp->accelScaleSet(1.0f);              // the actor's vt+0x78(1)
    template_->refresh(a.player());               // vt+0xBC
    const i32 generic = template_->genericAction();  // vt+0xB0
    Actor* zombie = instanceOf<Actor>(template_->object);  // 0x10090330
    BaseEnemy_Puppet* zp = zombie ? dynamic_cast<BaseEnemy_Puppet*>(zombie->puppet()) : nullptr;

    if (!pp || !zp) return abort ? kAborted : kRunning;  // [I] the DLL reads through them

    // The anchor: the zombie's head (its puppet's vt+0xF4, 0x1008D5A0: the Head bone's matrix after
    // the physics) brought onto the zombie object's ground: its offset from the object taken into
    // the object's frame (0x100246B0), its z dropped, and back
    core::Vec3 anchor = translation(zp->headMatrix());
    const core::Mat4 Z = zp->matrix();  // vt+0x3C
    const f32 dx = anchor.x - Z.m[12], dy = anchor.y - Z.m[13], dz = anchor.z - Z.m[14];
    const core::Mat4 Zi = rigidInverseRows(Z);
    const f32 lx = (Zi.m[4] * dy + Zi.m[0] * dx) + Zi.m[8] * dz;
    const f32 ly = (Zi.m[5] * dy + Zi.m[1] * dx) + Zi.m[9] * dz;
    const f32 lz = 0.0f;
    const f32 wx = (Z.m[0] * lx + Z.m[4] * ly) + Z.m[8] * lz;
    const f32 wy = (Z.m[1] * lx + Z.m[5] * ly) + Z.m[9] * lz;
    const f32 wz = (Z.m[2] * lx + Z.m[6] * ly) + Z.m[10] * lz;

    anchor = {Z.m[12] + wx, Z.m[13] + wy, Z.m[14] + wz};

    // The finishing action (the generic 0x1000003 for the player's category, 0x100D14C0) and where
    // it is: its length times the node's ratio while it's the action wanted and not still waiting
    // for its request (0x10273500, 0x102731E0, 0x10273260(−1)), else 0
    const i32 action = pp->genericLookup(kFinishHim);
    f32 time = 0.0f, ratio = 0.0f;
    if (pp->actions().action() == action && !pp->actions().pending(action)) {
        const f32 length = pp->actionDuration(action);
        ratio = pp->actions().nodeRatio(-1);
        time = ratio * length;
    }

    // Where the body should be: its SnapBox1 bone at that time (0x10273050:
    // ACT_ActionItemBonePosGet, item 0) through the body's matrix (0x10012790), the body's frame
    // relative to it (0x1005F560, 0x10012790); the bone turned about the body's position until its
    // horizontal offset points at the anchor (0x10300540, 0x102FF610), then put on the anchor; the
    // body's frame through it. [I] Without the bone the matrix is the identity (the DLL's stays
    // uninitialised).
    const core::Mat4 P = pp->matrix();  // vt+0x3C
    core::Mat4 B;
    ai.ACT_ActionItemBonePosGet(pp->actions().kit(), action, 0, time, i64(kSnapBox1), &B);
    B = mulRows(B, P);
    const core::Mat4 R = mulRows(P, inverseRows(B));
    const core::Vec3 toBone{B.m[12] - P.m[12], B.m[13] - P.m[13], 0.0f};
    const core::Vec3 toAnchor{anchor.x - P.m[12], anchor.y - P.m[13], 0.0f};
    const f32 angle = signedAngle(toBone, toAnchor, kUp);

    B = mulRows(B, rotationAbout(translation(P), kUp, angle));
    B.m[12] = anchor.x;
    B.m[13] = anchor.y;
    B.m[14] = anchor.z;
    core::Mat4 T = mulRows(R, B);

    // The pull: k = (3.33 × ratio)², at most 1 (a third of the action brings it to 1); the
    // position lerped by max(6 dt, k) within 0..1, the rotation slerped by max(8 dt, k)
    // (0x102FEFB0)
    f32 k = ratio * 3.3333333f;
    if (1.0f - k < 0.0f) k = 1.0f;
    k = k * k;
    f32 move = dt * 6.0f;
    if (move - k < 0.0f) move = k;
    f32 tPos = move < 0.0f ? 0.0f : move;
    if (1.0f - move < 0.0f) tPos = 1.0f;
    core::Vec3 pos{(T.m[12] - P.m[12]) * tPos + P.m[12], (T.m[13] - P.m[13]) * tPos + P.m[13],
                   (T.m[14] - P.m[14]) * tPos + P.m[14]};
    f32 turn = dt * 8.0f;

    if (turn - k < 0.0f) turn = k;
    T = matrixSlerp(P, T, turn);
    T.m[12] = pos.x;
    T.m[13] = pos.y;
    T.m[14] = pos.z;

    // The move held back by the DYN's spheres: for each of the first three that is there and on
    // (DYN_ZDMTypeGet, DYN_ZDMFlagsGet bit 2), a ray from its centre now to its centre at the new
    // frame, lengthened by its size (DYN_ZDMSizeGet), mask 0x1002, the puppet's un-collided objects
    // (+0x250) ignored, world 0, context 2; the move cut to the nearest hit's share of a ray (0
    // when the hit is within the sphere's size)
    if (1e-07f < std::fabs(pos.x - P.m[12]) || 1e-07f < std::fabs(pos.y - P.m[13]) ||
        1e-07f < std::fabs(pos.z - P.m[14])) {
        physics::Interface& phys = *g_physics_Interface;
        struct Query {
            physics::zd_Ray* ray = nullptr;
            physics::zd_QueryParams* params = nullptr;
            physics::zd_Result* result = nullptr;
        } q[3];
        for (Query& e : q) {
            e.params = phys.zd_QueryParamsNew();
            e.ray = phys.zd_RayNew();
        }

        zd_MDF* dyn = pp->dyn();  // +0x1F8
        const std::vector<zd_OBJ*> ignored = pp->unColList();  // (0x10043FF0: a copy)
        f32 sizes[3];

        for (i64 i = 0; i < 3; i++) {
            sizes[i] = -1.0f;
            if (ai.DYN_ZDMTypeGet(dyn, i) == -1 || (ai.DYN_ZDMFlagsGet(dyn, i) & 2) != 0) continue;
            core::Vec3 l;
            ai.DYN_ZDMLocalPosGet(dyn, i, &l);
            const core::Vec3 from{P.m[12] + ((P.m[4] * l.y + P.m[0] * l.x) + P.m[8] * l.z),
                                  P.m[13] + ((P.m[5] * l.y + P.m[1] * l.x) + P.m[9] * l.z),
                                  P.m[14] + ((P.m[6] * l.y + P.m[2] * l.x) + P.m[10] * l.z)};
            const f32 ex = (T.m[4] * l.y + T.m[0] * l.x) + T.m[8] * l.z;
            const f32 ey = (T.m[5] * l.y + T.m[1] * l.x) + T.m[9] * l.z;
            const f32 ez = (T.m[6] * l.y + T.m[2] * l.x) + T.m[10] * l.z;
            core::Vec3 d{(T.m[12] + ex) - from.x, (T.m[13] + ey) - from.y, (T.m[14] + ez) - from.z};

            if (!(1e-07f < std::fabs(d.x) || 1e-07f < std::fabs(d.y) || 1e-07f < std::fabs(d.z))) continue;

            // 0x10011710: the length, the direction made unit
            const f32 len = std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
            if (0.0f < len) {
                const f32 inv = 1.0f / len;
                d = {inv * d.x, inv * d.y, inv * d.z};
            }

            const f32 size = ai.DYN_ZDMSizeGet(dyn, i);
            sizes[i] = size;
            const f32 s = size + len;
            d = {d.x * s, d.y * s, d.z * s};
            Query& e = q[i];
            e.ray->zd_Set(&from, &d);
            e.params->zd_QueryMaskSet(0x1002, 0);
            for (zd_OBJ* o : ignored) e.params->zd_IgnoreObject(o);
            physics::zd_World* world = phys.zd_WorldGet(0);
            e.ray->zd_Commit();
            e.params->zd_Commit();
            if (e.result) phys.zd_ResultRelease(e.result);
            e.result = phys.zd_CastRayWorld(2, world, e.ray, 1, e.params);
        }

        phys.zd_QueriesRun(2);
        f32 share = 1.0f;
        for (int i = 0; i < 3; i++) {
            const Query& e = q[i];
            if (!(0.0f < sizes[i]) || !e.result || e.result->zd_CountGet() == 0) continue;
            f32 r = 0.0f;
            const physics::zd_CastHit* hit = e.result->zd_HitGet(0);
            if (sizes[i] <= hit->distance && hit->distance != sizes[i]) r = hit->distance / e.ray->zd_LengthGet();
            if (r < share) share = r;
        }

        f32 c = share < 0.0f ? 0.0f : share;
        if (1.0f - share < 0.0f) c = 1.0f;
        pos = {(pos.x - P.m[12]) * c + P.m[12], (pos.y - P.m[13]) * c + P.m[13], (pos.z - P.m[14]) * c + P.m[14]};
        for (int i = 2; i >= 0; i--) {
            if (q[i].result) phys.zd_ResultRelease(q[i].result);
            if (q[i].params) phys.zd_QueryParamsRelease(q[i].params);
            if (q[i].ray) phys.zd_RayRelease(q[i].ray);
        }
    }

    // The body placed (vt+0xD8): the position, the frame's Y as the sight and the look, its Z as
    // the up, nothing else
    SteeringTarget cmd;
    cmd.pos = pos;
    cmd.dir = {T.m[4], T.m[5], T.m[6]};
    cmd.up = {T.m[8], T.m[9], T.m[10]};
    cmd.look = cmd.dir;
    pp->place(cmd);

    // The zombie not playing its own reaction (+0x21C) and alive: its head smashed (vt+0x5C(1),
    // 0x100861D0) once k is 1, every frame from then on
    if (zp->actions().generic() != kFinishHim && 0.0f < zombie->health() && 1.0f <= k) zp->effectSignal(1);

    if (generic_ != generic) pp->playGenericAction(generic, false, false, 0);  // 0x1025BF90
    generic_ = generic;

    // Done once the generic action isn't waiting for its request (0x1025BEE0 -> 0x10273530) and
    // has played (0x1025BEA0)
    const PuppetActions& acts = pp->actions();
    const bool waiting = acts.generic() == generic_ && acts.pending(acts.action());
    if (!waiting && acts.genericDone(generic_)) return kDone;

    return abort ? kAborted : kRunning;
}

void zd_BehaviourFinishHim::exit(bool aborted) {
    // 0x100F96D0
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    a.followModeSet(0);
    if (template_ && objectRef_ && g_AIFunctionTable->SCR_ObjRefResolve(objectRef_)) template_->endUse(aborted);
    a.interactionsAllow(true);
    if (viewMode_) {
        viewMode_ = false;
        if (p) p->viewModeSet(0, 0.2f);
    }

    if (p) p->softColGet()->excludedSet(0, 6);
}

}  // namespace rabbids
