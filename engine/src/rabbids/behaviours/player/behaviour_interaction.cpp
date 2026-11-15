#include "rabbids/behaviours/player/behaviour_interaction.h"

#include <cmath>

#include "rabbids/camera/cam_mode_params.h"
#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/entity/entity_command.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/gpe/interactive_objects_manager.h"
#include "rabbids/gpe/interactive_template.h"
#include "rabbids/gpe/loot/loot_trace.h"
#include "rabbids/interfaces.h"
#include "rabbids/matrix.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {
constexpr i32 kMove = 38, kWait = 39, kCrouchWait = 210, kCrouchMove = 211;
constexpr i64 kSignalViewMode = 1009, kSignalWalk = 6005;

bool nonNull(core::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }

// FUN_100113D0(0, to, maxStep): `to` limited to maxStep either way
f32 moveToward0(f32 to, f32 maxStep) {
    if (maxStep < std::fabs(to - 0.0f)) return 0.0f <= to - 0.0f ? maxStep * 1.0f + 0.0f : maxStep * -1.0f + 0.0f;
    return to;
}

// 0x100F5080: a signal of `list` with id `id` crossed this frame (any flags)
bool signalCrossed(HumanPuppet& p, i64 list, i64 id) {
    zd_MDF* kit = p.actions().kit();
    if (!kit) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.ACT_CurNumSignalsGet(kit, list);
    for (i64 i = 0; i < n; i++)
        if (ai.ACT_CurSignalIdIdGet(kit, list, i) == id) return true;

    return false;
}
}  // namespace

zd_BehaviourInteraction::zd_BehaviourInteraction(InteractiveTemplate* t) { templateSet(t); }

void zd_BehaviourInteraction::templateSet(InteractiveTemplate* t) {
    template_ = t;
    templateLife_ = t ? t->zd_Life() : std::weak_ptr<const char>{};
}

void zd_BehaviourInteraction::enter(bool) {
    // 0x100F8520
    PlayableActor& a = *actor_;
    template_ = interactionTemplate();
    if (template_ && template_->object)
        loot_trace::line("interaction 0x34 ENTER: template object %08X (serial %u) generic 0x%X third-person %d "
                         "walk-in %d teleport %d",
                         template_->object->zd_SaveKeyGet(), template_->object->zd_DebugSerialGet(),
                         template_->genericAction(), template_->needToUseThirdPersonView() ? 1 : 0,
                         template_->reachPosition() ? 1 : 0, template_->reachTeleport() ? 1 : 0);
    state_ = 0;
    viewMode_ = false;
    timer_ = template_ && template_->reachPosition() ? 1.5f : 0.0f;  // vt+0xA0: the walk-in's time
    if (HumanPuppet* p = a.puppet()) p->object->zd_MatrixGetM44(&start_);
    if (!template_ || !template_->object) return;
    if (template_->needToUseThirdPersonView()) thirdPersonEnter();  // +0x34

    // The template's objects the puppet doesn't collide with (its own: 0x10272350)
    if (HumanPuppet* p = a.puppet())
        for (i32 i = 0; i < template_->unColCount(); i++) p->unColAdd(template_->unColObject(i));

    // 38 Weapon_Move (211 already in a crouch area) unless the template asks for 0x35 (vt+0xE8)
    if (!template_->interaction35()) {
        if (HumanPuppet* p = a.puppet()) p->playAction(a.inCrouchArea() ? kCrouchMove : kMove, true, false, 0);
    }

    a.interactionsAllow(template_->canUseInteractiveTemp());  // +0xF60 = m_CanUseInteractiveTemp

    // A generic action 0x1000008 (a corpse's loot): the actor's object matrix kept (0x100F6900), to
    // be put back after the exit
    if (template_->genericAction() == 0x1000008) {
        core::Mat4 frame;
        a.object->zd_MatrixGetM44(&frame);
        a.interactionFrameKeep(frame);
    }
}

void zd_BehaviourInteraction::thirdPersonEnter() {
    // 0x100F8520's third-person part (+0x34): the weapon lowered (vt+0x12C(-1) -> 0x100E5A40(-1));
    // the camera's third person by the template's camera fields; the soft collision's excluded bits
    // 6 (vt+0x94(0) -> vt+0xE0 -> 0x100130C0); the template's render-parameter modifier on
    PlayableActor& a = *actor_;
    a.lowerWeapon(-1.0f);
    const InteractiveTemplate::zd_Camera& c = template_->camera();
    CAM_PlayableActorCamera* cam = a.camera();  // (+0xBC4)

    // A custom camera's block (0x100F5290) on the actor's object, or with the default pivot on the
    // template's, at its offset, turned by a half turn when the template's direction goes the
    // object's sight's way (0x10024BE0(π))
    auto custom = [&](i32 actionSet, f32 in, f32 out, bool collide) {
        zd_OBJ* on = a.object;
        core::Mat4 m;  // DAT_1035C090: the identity
        if (c.pivotDefault && template_->object) {  // +0x50
            on = template_->object;
            m.at(0, 3) = c.pivotDefaultOffset.x;
            m.at(1, 3) = c.pivotDefaultOffset.y;
            m.at(2, 3) = c.pivotDefaultOffset.z;
            const core::Vec3 d = template_->direction();  // vt+0x6C
            const core::Vec3 s = on->zd_SightGet();       // vt+0x2C
            if (0.0f < s.y * d.y + d.x * s.x + s.z * d.z) {
                m.at(0, 0) = -1.0f;
                m.at(1, 1) = -1.0f;
            }
        }

        return zd_CamModeParamsCustom(on, actionSet, m, in, out, c.focale, true, c.viewControlled, collide);
    };

    if (cam) {
        zd_OBJ* pivot = c.pivot ? g_ai_EngineInterface->zd_LevelObjectGet(c.pivot) : nullptr;  // (+0x70 loaded)
        if (c.mode == -1) {
            if (c.modeDefault == 0) {
                zd_CamModeParams q;  // 0x100F46A0
                q.camMode = 0;
                q.firstToThirdTime = c.blendInDefault;
                q.thirdToFirstTime = c.blendOutDefault;
                q.focal = c.focale;
                q.flag2C = true;
                q.flag2D = c.viewControlled;
                q.collide = c.collisionDefault;
                cam->thirdPersonRequest(q);  // 0x10193610
            } else if (c.modeDefault == 5) {
                cam->thirdPersonRequest(
                    custom(c.actionDefault, c.blendInDefault, c.blendOutDefault, c.collisionDefault));
            } else {
                cam->thirdPersonRequest(c.modeDefault);  // 0x10193630
            }

            // With m_CameraViewControlled, the camera's limits (+0x154..+0x160) are the template's
            // m_CameraViewControlledLimits (+0x90..+0x9C), for these modes only, not for mode 4 or 5
            // of m_CameraMode itself (0x100F8520; the shipped data keeps the .rflxi's -1, 1, -1, 1)
            if (c.viewControlled) cam->zd_LimitsSet(c.viewLimits[0], c.viewLimits[1], c.viewLimits[2], c.viewLimits[3]);
        } else if (c.mode == 4 && pivot) {
            zd_CamModeParams q;  // 0x100F5240
            q.camMode = 4;
            q.object = pivot;
            q.firstToThirdTime = c.blendIn;
            q.thirdToFirstTime = c.blendOut;
            q.focal = c.focale;
            q.flag2C = true;
            q.flag2D = c.viewControlled;
            q.collide = c.collision;
            cam->thirdPersonRequest(q);
        } else if (c.mode == 5) {
            cam->thirdPersonRequest(custom(c.action, c.blendIn, c.blendOut, c.collision));
        } else {
            cam->thirdPersonRequest(c.mode);
        }
    }

    if (HumanPuppet* p = a.puppet()) p->softColGet()->excludedSet(6, 0);
    if (const i32 id = template_->renderParamId(); id != -1)  // vt+0xE4
        if (zd_MDF* m = g_AIFunctionTable->WOR_MDFGetByID(0x28, id)) g_AIFunctionTable->MDF_ControlApplySet(m, 1);
}

bool zd_BehaviourInteraction::walkIn(f32 dt) {
    // 0x101049C0's walk-in, run every update while the time left (+0x1C) is above 0: true once the
    // actor stands where the interaction wants it (the use begins), false while it walks (the
    // update ends running). Where the actor goes:
    //  - no waypoint, or the template doesn't ask for the position (vt+0xA0): the template's point
    //    less its height, facing against its direction (its up the cross of the horizontal side and
    //    that), the puppet's frame adjustment for the generic action (vt+0x138). With m_Reach_Teleport
    //    (vt+0xDC) the actor is placed there at once (two sphere sweeps, 0x1025C8C0, not cut);
    //  - a waypoint with the position: the waypoint's frame (vt+0x3C). With the teleport the actor is
    //    placed on it at once (0x1025C8C0, still and cut). Without it the actor walks to it, and with
    //    m_Reach_Orientation (vt+0xA4) its rotation is slerped from the one the behaviour started
    //    with toward the waypoint's by 1 - 0.9 of the share of the way left, the sight then exact.
    // Every case then goes on to the command (below), as the DLL does.
    PlayableActor& a = *actor_;
    HumanPuppet* puppet = a.puppet();
    bool cut = true;     // local_8c: the final placement is a cut unless the teleport placed the actor
    bool exact = false;  // local_5: the sight is to be faced exactly (the orientation was slerped)
    core::Mat4 frame;    // local_7c..local_4c: the side, the sight, the up and the position
    zd_OBJ* waypoint = template_->reachWaypoint();  // vt+0xD8

    if (!waypoint || !template_->reachPosition()) {
        core::Vec3 pos = template_->point();       // vt+0x70
        pos.z = pos.z - template_->pointHeight();  // vt+0x60
        core::Vec3 d = template_->direction();     // vt+0x6C
        if (nonNull(d)) {
            const f32 n = 1.0f / std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);
            d = {n * d.x, n * d.y, n * d.z};
        }

        d = d * -1.0f;
        core::Vec3 side{1.0f, 0.0f, 0.0f};  // DAT_1035C0D0 for a vertical direction
        if (1e-07f < std::fabs(std::fabs(d.z) - 1.0f)) {
            const f32 k = 1.0f / std::sqrt(d.x * d.x + d.y * d.y);
            side = {k * d.y, k * -d.x, 0.0f};
        }

        const core::Vec3 up{side.y * d.z - side.z * d.y, side.z * d.x - side.x * d.z, side.x * d.y - side.y * d.x};
        const core::Vec3 axes[] = {side, d, up, pos};
        for (int i = 0; i < 4; ++i) {
            frame.m[i * 4] = axes[i].x;
            frame.m[i * 4 + 1] = axes[i].y;
            frame.m[i * 4 + 2] = axes[i].z;
        }

        // 0x101049C0 resolves the generic action, then calls the active puppet's vt+0x138.
        if (puppet) puppet->zd_InteractionFrameAdjust(frame, puppet->genericLookup(template_->genericAction()));
        if (template_->reachTeleport()) {
            teleport(frame);
            cut = false;
        }
    } else {
        waypoint->zd_MatrixGetM44(&frame);  // vt+0x3C
        const core::Vec3 pos{frame.m[12], frame.m[13], frame.m[14]};
        if (template_->reachTeleport()) {
            a.placeAt(pos, {frame.m[4], frame.m[5], frame.m[6]}, {frame.m[8], frame.m[9], frame.m[10]}, false, true,
                      template_->needToResetAimOrientation(), true);
        } else if (template_->reachOrientation() && puppet) {
            // How far along the walk is: 1 - 0.9 of the share of the way from the behaviour's start
            // that the puppet's object still has to go (1 when the start is on the waypoint)
            const core::Vec3 startPos{start_.m[12], start_.m[13], start_.m[14]};
            const core::Vec3 here = puppet->object->zd_PosGet();
            const f32 dy = startPos.y - pos.y, dx = startPos.x - pos.x, dz = startPos.z - pos.z;
            const f32 whole = std::sqrt((dy * dy + dx * dx) + dz * dz);
            f32 t = 1.0f;

            if (0.0001f < whole) {
                const f32 ey = here.y - pos.y, ex = here.x - pos.x, ez = here.z - pos.z;
                f32 share = std::sqrt((ey * ey + ex * ex) + ez * ez) / whole;
                if (1.0f - share < 0.0f) share = 1.0f;
                t = 1.0f - share * 0.9f;
            }

            const core::Mat4 turned = matrixSlerp(start_, frame, t);  // 0x102FEFB0
            for (int i = 0; i < 12; ++i) frame.m[i] = turned.m[i];
            exact = true;
        }
    }

    const core::Vec3 pos{frame.m[12], frame.m[13], frame.m[14]};
    const core::Vec3 sight{frame.m[4], frame.m[5], frame.m[6]};
    const core::Vec3 up{frame.m[8], frame.m[9], frame.m[10]};

    // The look: toward the template's point from the eye, at most pi rad/s, about the object's X
    // (the commode's pitch, 0x10101D76, without the 0.2 m)
    core::Vec3 look = puppet ? puppet->look() : core::Vec3{0.0f, 1.0f, 0.0f};  // 0x10024220
    const core::Vec3 eye = a.eye();                                            // vt+0x5C
    const core::Vec3 tp = template_->point();
    const core::Vec3 toward{tp.x - eye.x, tp.y - eye.y, tp.z - eye.z};

    if (nonNull(toward)) {
        const f32 n = 1.0f / std::sqrt(toward.y * toward.y + toward.x * toward.x + toward.z * toward.z);
        const f32 vz = n * toward.z;
        const f32 diff = std::asin(look.z) - std::asin(vz);

        if (1e-07f < std::fabs(diff)) {
            const core::Vec3 ax = a.object->zd_XAxisGet();                  // vt+0x24
            look = rotateCW(look, moveToward0(diff, dt * 3.1415927f), ax);  // 0x103016D0
        }
    }

    // The command: to the point within 1e-4, arriving at m_SpeedAtInteractionPosition's share of the
    // maximum (below 0 the current speed's), cruising at the maximum; the sight and its up (exact
    // after the orientation's slerp), the look
    f32 ratio = template_->approachSpeedRatio();  // vt+0x64
    if (ratio < 0.0f) ratio = a.maxSpeed() <= 0.0001f ? 0.0f : a.speed() / a.maxSpeed();
    zd_EntityCommand cmd;
    zd_CommandSpeed arrive;
    arrive.factor2(ratio);
    cmd.goTo(pos, 0.0001f, arrive);  // 0x1025A420
    cmd.speed.factor2(1.0f);
    cmd.sight.direction(sight);
    cmd.sight.up = up;  // 0x1025A4A0
    cmd.sight.exact = cmd.sight.exact || exact;
    cmd.look.direction(look);
    a.commandSubmit(cmd);  // 0x1025B880
    // (The DLL then writes the direction toward the point into its copy of the command's look, after
    // the submit: no effect.)

    // Arrived: at the point (the actor's and the puppet's positions within 0.001 of it with no
    // speed to arrive at; with one, within a tenth of it, or past it along the way in: the path from
    // the point less its direction in the horizontal plane to the point plus the sight)
    bool arrived;
    if (ratio == 0.0f) {
        arrived = a.reached(pos, up, 0.001f);  // vt+0xE8
    } else {
        const core::Vec3 o = a.object->zd_PosGet();
        core::Vec3 dir{pos.x - o.x, pos.y - o.y, 0.0f};
        if (nonNull(dir)) {
            const f32 n = 1.0f / std::sqrt(dir.y * dir.y + dir.x * dir.x);
            dir = {n * dir.x, n * dir.y, n * 0.0f};
        } else {
            dir = sight;
        }

        const core::Vec3 prev{pos.x - dir.x, pos.y - dir.y, pos.z - dir.z};
        const core::Vec3 next{sight.x + pos.x, sight.y + pos.y, sight.z + pos.z};
        arrived = a.reachedOnPath(prev, pos, next, up, ratio * 0.1f);  // 0x102564B0
    }

    if (!arrived) return false;
    a.puppetPlace(false, true, cut);  // vt+0xB0: the puppet placed at the actor
    if (!a.facing(sight, 0.017453292f)) {  // vt+0xEC, 0x3C8F4730
        a.object->zd_SightBankingSet(&sight, &up);  // vt+0x30
        if (puppet) puppet->keptSightSet(sight);    // +0xD4
    }

    return true;
}

void zd_BehaviourInteraction::teleport(core::Mat4& frame) {
    // 0x101049C0's teleport branch: the point's two sphere sweeps (0x10062230 / 0x10064DA0) stop the
    // actor at an obstacle on the way in, then place its feet on the ground. World/context 0, one
    // hit, query mask 0x1002; the DLL does not exclude the corpse or the player. The actor is placed
    // (0x1025C8C0: not still, not cut) and the frame's position is the swept one.
    PlayableActor& a = *actor_;
    physics::Interface& physics = *g_physics_Interface;
    core::Vec3 pos{frame.m[12], frame.m[13], frame.m[14]};
    auto* params = physics.zd_QueryParamsNew();
    auto* sweep = physics.zd_SphereSweepNew();

    params->zd_QueryMaskSet(0x1002, 0);
    auto cast = [&](f32 radius, core::Vec3 origin, core::Vec3 delta, f32& distance) {
        sweep->zd_Set(radius, &origin, &delta);
        sweep->zd_Commit();
        params->zd_Commit();
        auto* result = physics.zd_CastSphereSweepWorld(0, physics.zd_WorldGet(0), sweep, 1, params);
        physics.zd_QueriesRun(0);
        bool hit = false;
        if (result && result->zd_CountGet()) {
            if (const auto* first = result->zd_HitGet(0)) {
                distance = first->distance;
                hit = true;
            }
        }

        if (result) physics.zd_ResultRelease(result);
        return hit;
    };

    const core::Vec3 from = a.object->zd_PosGet();
    const core::Vec3 delta = pos - from;
    f32 distance;

    if (std::fabs(delta.x) > 1e-07f || std::fabs(delta.y) > 1e-07f || std::fabs(delta.z) > 1e-07f) {
        const f32 length = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
        const core::Vec3 direction = delta * (1.0f / length);
        if (cast(0.3f, {from.x, from.y, from.z + 1.0f}, delta, distance)) pos = from + direction * distance;
    }

    if (cast(0.2f, {pos.x, pos.y, pos.z + 1.0f}, {0.0f, 0.0f, -2.0f}, distance))
        pos.z = (pos.z + 1.0f) - (distance + 0.2f);
    physics.zd_QueryParamsRelease(params);
    physics.zd_SphereSweepRelease(sweep);
    loot_trace::line("interaction walk-in: from %.3f,%.3f,%.3f to %.3f,%.3f,%.3f (the template's point %.3f,%.3f,%.3f)",
                     f64(from.x), f64(from.y), f64(from.z), f64(pos.x), f64(pos.y), f64(pos.z),
                     f64(template_->point().x), f64(template_->point().y), f64(template_->point().z));
    frame.m[12] = pos.x;
    frame.m[13] = pos.y;
    frame.m[14] = pos.z;
    a.placeAt(pos, {frame.m[4], frame.m[5], frame.m[6]}, {frame.m[8], frame.m[9], frame.m[10]}, false, false,
              template_->needToResetAimOrientation(), false);
}

i32 zd_BehaviourInteraction::update(f32 dt, bool abort) {
    // 0x101049C0
    PlayableActor& a = *actor_;
    const AIManager* am = AIManager::instance();
    const InteractiveObjectsManager* m = am ? am->interactiveObjects() : nullptr;

    template_ = interactionTemplate();
    if (!template_ || !template_->object || !m || !m->registered(template_) || template_->cancelled()) {
        loot_trace::line("interaction 0x34 ABORTS: template %d object %d manager %d registered %d cancelled %d",
                         template_ ? 1 : 0, template_ && template_->object ? 1 : 0, m ? 1 : 0,
                         m && template_ && m->registered(template_) ? 1 : 0,
                         template_ && template_->cancelled() ? 1 : 0);
        if (template_) template_->cancelledClear();

        return kAborted;
    }

    HumanPuppet* p = a.puppet();
    if (p) p->accelScaleSet(1.0f);  // the actor's vt+0x78
    template_->refresh(a.player());  // vt+0xBC
    const i32 generic = template_->genericAction();  // vt+0xB0
    if (state_ == 0) {
        timer_ = timer_ - dt;
        if (0.0f < timer_ && !walkIn(dt)) return abort ? kAborted : kRunning;  // not there yet
        loot_trace::line("interaction 0x34 state 0: the template's use (feet z %.3f fall reference %.3f)",
                         f64(a.object->zd_PosGet().z), f64(a.fallReference()));
        template_->use(a.player());  // vt+0xC8 (a crouch area marks the actor in it)
        if (!template_->interaction35()) {
            if (p) {
                p->playAction(a.inCrouchArea() ? kCrouchWait : kWait, true, false, 0);
                p->playGenericAction(generic, false, false, 0);  // 0x1025BF90
            }

            state_ = 1;
        } else {
            state_ = 2;
        }
    } else if (state_ == 1) {
        if (generic_ != generic && p) p->playGenericAction(generic, false, false, 0);
        generic_ = generic;
        if (p) viewMode(signalCrossed(*p, kSignalViewMode, 0));  // 0x100F5080, 0x100F6450

        // m_needToResetAimOrientation (+0x35) with a first-person puppet (vt+0x94(1)): its pitch
        // eased toward 0 (0x100F68A0)
        if (p && template_->needToResetAimOrientation())
            if (auto* fp = dynamic_cast<HumanPuppetFPS*>(p->puppetOfKind(1))) fp->pitchEase(dt);
        if (p && p->actions().genericDone(generic_)) state_ = 2;  // 0x1025BEA0
        if (p && p->signalNow(kSignalWalk)) a.walkCommand();  // 0x100F5A50
        if (loot_trace::on()) {
            // ZD_LOOT_TRACE: every half second of the wait, where it stands (a loot that never ends)
            waitTrace_ += dt;
            if (state_ == 2 || waitTrace_ >= 0.5f) {
                waitTrace_ = 0.0f;
                loot_trace::line("interaction 0x34 %s: generic 0x%X feet z %.3f fall reference %.3f template in-use "
                                 "%d enabled %d",
                                 state_ == 2 ? "DONE" : "waiting", generic_, f64(a.object->zd_PosGet().z),
                                 f64(a.fallReference()), template_->inUse() ? 1 : 0, template_->enabled() ? 1 : 0);
                if (DRCManager* drc = DRCManager::instance()) drc->zd_LootTrace("while the interaction waits");
            }
        }
    }

    if (state_ == 2) return kDone;
    return abort ? kAborted : kRunning;
}

void zd_BehaviourInteraction::viewMode(bool on) {
    // 0x100F6450: the puppet's view mode 2 while on (vt+0x1C8, 0.2 s), 0 after
    if (viewMode_ == on) return;
    viewMode_ = on;
    if (HumanPuppet* p = actor_->puppet()) p->viewModeSet(on ? 2 : 0, 0.2f);
}

void zd_BehaviourInteraction::exit(bool aborted) {
    // 0x100FA480: the template's use over (vt+0xCC), the collisions back, the camera back to the
    // first person (0x101935F0(0)), interactions allowed again, with the third-person view the
    // weapon raised (0x100E5870, waiting unless aborted), the render-parameter modifier off, the
    // soft collision's excluded bits 6 cleared; a generic action 0x1000008 or 0x1000009 (a corpse's
    // loot) arms the six frames after which the actor is put back at the frame the enter kept
    // (0x100E0770); the view mode back.
    loot_trace::line("interaction 0x34 EXIT: aborted %d state %d", aborted ? 1 : 0, state_);
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    template_ = interactionTemplate();
    if (template_) {
        template_->endUse(aborted);
        if (p)
            for (i32 i = 0; i < template_->unColCount(); i++) p->unColRemove(template_->unColObject(i));
    }

    if (CAM_PlayableActorCamera* cam = a.camera()) cam->firstPersonRequest(false);
    a.interactionsAllow(true);
    if (template_ && template_->needToUseThirdPersonView()) a.raiseWeapon(!aborted);
    if (template_)
        if (const i32 id = template_->renderParamId(); id != -1)
            if (zd_MDF* md = g_AIFunctionTable->WOR_MDFGetByID(0x28, id)) g_AIFunctionTable->MDF_ControlApplySet(md, 0);
    p = a.puppet();
    if (p) p->softColGet()->excludedSet(0, 6);
    if (template_) {
        const i32 action = template_->genericAction();  // vt+0xB0
        if (action == 0x1000008 || action == 0x1000009) a.interactionFrameRestore();
    }

    if (viewMode_ && p) p->viewModeSet(0, 0.2f);
}

void zd_BehaviourExtractVirucide::enter(bool resumed) {
    zd_BehaviourInteraction::enter(resumed);
    if (InteractiveTemplate* t = interactionTemplate())
        if (DRCManager* drc = DRCManager::instance()) drc->mashingOpen(doctor_ ? 2 : 3, t->object);
}

void zd_BehaviourExtractVirucide::exit(bool aborted) {
    zd_BehaviourInteraction::exit(aborted);
    if (aborted)
        if (DRCManager* drc = DRCManager::instance()) drc->mashingClose();
}

}  // namespace rabbids
