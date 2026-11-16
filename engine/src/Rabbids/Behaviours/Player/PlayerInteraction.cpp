#include "Rabbids/Behaviours/Player/PlayerInteraction.h"

#include <cmath>

#include "Rabbids/Camera/cam_mode_params.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/Flow/cheat_gate.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Managers/AchievementManager.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Puppet/Puppet.h"

// PlayerInteraction (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerInteraction.cpp          (no class of its own)
//   PlayerInteraction.cpp             (no class of its own)
//   PlayerInteraction.cpp              (no class of its own)
//   PlayerInteraction.cpp        (no class of its own)
namespace Rabbids {

namespace {
constexpr i32 kMove = 38, kWait = 39, kCrouchWait = 210, kCrouchMove = 211;
constexpr i64 kSignalViewMode = 1009, kSignalWalk = 6005;

bool nonNull(Gear::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }

// FUN_100113D0(0, to, maxStep): `to` limited to maxStep either way
f32 moveToward0(f32 to, f32 maxStep) {
    if (maxStep < std::fabs(to - 0.0f)) return 0.0f <= to - 0.0f ? maxStep * 1.0f + 0.0f : maxStep * -1.0f + 0.0f;
    return to;
}

// 0x100F5080: a signal of `list` with id `id` crossed this frame (any flags)
bool signalCrossed(HumanPuppet& p, i64 list, i64 id) {
    MDF* kit = p.actions().kit();
    if (!kit) return false;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const i64 n = ai.ACT_CurNumSignalsGet(kit, list);
    for (i64 i = 0; i < n; i++)
        if (ai.ACT_CurSignalIdIdGet(kit, list, i) == id) return true;

    return false;
}
}  // namespace

BehaviourInteraction::BehaviourInteraction(InteractiveTemplate* t) { templateSet(t); }

void BehaviourInteraction::templateSet(InteractiveTemplate* t) {
    template_ = t;
    templateLife_ = t ? t->life() : std::weak_ptr<const char>{};
}

void BehaviourInteraction::enter(bool) {
    // 0x100F8520
    PlayableActor& a = *actor_;
    template_ = interactionTemplate();
    if (template_ && template_->object)
        loot_trace::line("interaction 0x34 ENTER: template object %08X (serial %u) generic 0x%X third-person %d "
                         "walk-in %d teleport %d",
                         template_->object->saveKeyGet(), template_->object->debugSerialGet(),
                         template_->genericAction(), template_->needToUseThirdPersonView() ? 1 : 0,
                         template_->reachPosition() ? 1 : 0, template_->reachTeleport() ? 1 : 0);
    state_ = 0;
    viewMode_ = false;
    timer_ = template_ && template_->reachPosition() ? 1.5f : 0.0f;  // vt+0xA0: the walk-in's time
    if (HumanPuppet* p = a.puppet()) p->object->matrixGetM44(&start_);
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
        Gear::Mat4 frame;
        a.object->matrixGetM44(&frame);
        a.interactionFrameKeep(frame);
    }
}

void BehaviourInteraction::thirdPersonEnter() {
    // 0x100F8520's third-person part (+0x34): the weapon lowered (vt+0x12C(-1) -> 0x100E5A40(-1));
    // the camera's third person by the template's camera fields; the soft collision's excluded bits
    // 6 (vt+0x94(0) -> vt+0xE0 -> 0x100130C0); the template's render-parameter modifier on
    PlayableActor& a = *actor_;
    a.lowerWeapon(-1.0f);
    const InteractiveTemplate::Camera& c = template_->camera();
    CAM_PlayableActorCamera* cam = a.camera();  // (+0xBC4)

    // A custom camera's block (0x100F5290) on the actor's object, or with the default pivot on the
    // template's, at its offset, turned by a half turn when the template's direction goes the
    // object's sight's way (0x10024BE0(π))
    auto custom = [&](i32 actionSet, f32 in, f32 out, bool collide) {
        OBJ* on = a.object;
        Gear::Mat4 m;  // DAT_1035C090: the identity
        if (c.pivotDefault && template_->object) {  // +0x50
            on = template_->object;
            m.at(0, 3) = c.pivotDefaultOffset.x;
            m.at(1, 3) = c.pivotDefaultOffset.y;
            m.at(2, 3) = c.pivotDefaultOffset.z;
            const Gear::Vec3 d = template_->direction();  // vt+0x6C
            const Gear::Vec3 s = on->sightGet();       // vt+0x2C
            if (0.0f < s.y * d.y + d.x * s.x + s.z * d.z) {
                m.at(0, 0) = -1.0f;
                m.at(1, 1) = -1.0f;
            }
        }

        return camModeParamsCustom(on, actionSet, m, in, out, c.focale, true, c.viewControlled, collide);
    };

    if (cam) {
        OBJ* pivot = c.pivot ? g_ai_EngineInterface->levelObjectGet(c.pivot) : nullptr;  // (+0x70 loaded)
        if (c.mode == -1) {
            if (c.modeDefault == 0) {
                CamModeParams q;  // 0x100F46A0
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
            if (c.viewControlled) cam->limitsSet(c.viewLimits[0], c.viewLimits[1], c.viewLimits[2], c.viewLimits[3]);
        } else if (c.mode == 4 && pivot) {
            CamModeParams q;  // 0x100F5240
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
        if (MDF* m = g_AIFunctionTable->WOR_MDFGetByID(0x28, id)) g_AIFunctionTable->MDF_ControlApplySet(m, 1);
}

bool BehaviourInteraction::walkIn(f32 dt) {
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
    Gear::Mat4 frame;    // local_7c..local_4c: the side, the sight, the up and the position
    OBJ* waypoint = template_->reachWaypoint();  // vt+0xD8

    if (!waypoint || !template_->reachPosition()) {
        Gear::Vec3 pos = template_->point();       // vt+0x70
        pos.z = pos.z - template_->pointHeight();  // vt+0x60
        Gear::Vec3 d = template_->direction();     // vt+0x6C
        if (nonNull(d)) {
            const f32 n = 1.0f / std::sqrt(d.y * d.y + d.x * d.x + d.z * d.z);
            d = {n * d.x, n * d.y, n * d.z};
        }

        d = d * -1.0f;
        Gear::Vec3 side{1.0f, 0.0f, 0.0f};  // DAT_1035C0D0 for a vertical direction
        if (1e-07f < std::fabs(std::fabs(d.z) - 1.0f)) {
            const f32 k = 1.0f / std::sqrt(d.x * d.x + d.y * d.y);
            side = {k * d.y, k * -d.x, 0.0f};
        }

        const Gear::Vec3 up{side.y * d.z - side.z * d.y, side.z * d.x - side.x * d.z, side.x * d.y - side.y * d.x};
        const Gear::Vec3 axes[] = {side, d, up, pos};
        for (int i = 0; i < 4; ++i) {
            frame.m[i * 4] = axes[i].x;
            frame.m[i * 4 + 1] = axes[i].y;
            frame.m[i * 4 + 2] = axes[i].z;
        }

        // 0x101049C0 resolves the generic action, then calls the active puppet's vt+0x138.
        if (puppet) puppet->interactionFrameAdjust(frame, puppet->genericLookup(template_->genericAction()));
        if (template_->reachTeleport()) {
            teleport(frame);
            cut = false;
        }
    } else {
        waypoint->matrixGetM44(&frame);  // vt+0x3C
        const Gear::Vec3 pos{frame.m[12], frame.m[13], frame.m[14]};
        if (template_->reachTeleport()) {
            a.placeAt(pos, {frame.m[4], frame.m[5], frame.m[6]}, {frame.m[8], frame.m[9], frame.m[10]}, false, true,
                      template_->needToResetAimOrientation(), true);
        } else if (template_->reachOrientation() && puppet) {
            // How far along the walk is: 1 - 0.9 of the share of the way from the behaviour's start
            // that the puppet's object still has to go (1 when the start is on the waypoint)
            const Gear::Vec3 startPos{start_.m[12], start_.m[13], start_.m[14]};
            const Gear::Vec3 here = puppet->object->posGet();
            const f32 dy = startPos.y - pos.y, dx = startPos.x - pos.x, dz = startPos.z - pos.z;
            const f32 whole = std::sqrt((dy * dy + dx * dx) + dz * dz);
            f32 t = 1.0f;

            if (0.0001f < whole) {
                const f32 ey = here.y - pos.y, ex = here.x - pos.x, ez = here.z - pos.z;
                f32 share = std::sqrt((ey * ey + ex * ex) + ez * ez) / whole;
                if (1.0f - share < 0.0f) share = 1.0f;
                t = 1.0f - share * 0.9f;
            }

            const Gear::Mat4 turned = matrixSlerp(start_, frame, t);  // 0x102FEFB0
            for (int i = 0; i < 12; ++i) frame.m[i] = turned.m[i];
            exact = true;
        }
    }

    const Gear::Vec3 pos{frame.m[12], frame.m[13], frame.m[14]};
    const Gear::Vec3 sight{frame.m[4], frame.m[5], frame.m[6]};
    const Gear::Vec3 up{frame.m[8], frame.m[9], frame.m[10]};

    // The look: toward the template's point from the eye, at most pi rad/s, about the object's X
    // (the commode's pitch, 0x10101D76, without the 0.2 m)
    Gear::Vec3 look = puppet ? puppet->look() : Gear::Vec3{0.0f, 1.0f, 0.0f};  // 0x10024220
    const Gear::Vec3 eye = a.eye();                                            // vt+0x5C
    const Gear::Vec3 tp = template_->point();
    const Gear::Vec3 toward{tp.x - eye.x, tp.y - eye.y, tp.z - eye.z};

    if (nonNull(toward)) {
        const f32 n = 1.0f / std::sqrt(toward.y * toward.y + toward.x * toward.x + toward.z * toward.z);
        const f32 vz = n * toward.z;
        const f32 diff = std::asin(look.z) - std::asin(vz);

        if (1e-07f < std::fabs(diff)) {
            const Gear::Vec3 ax = a.object->xAxisGet();                  // vt+0x24
            look = rotateCW(look, moveToward0(diff, dt * 3.1415927f), ax);  // 0x103016D0
        }
    }

    // The command: to the point within 1e-4, arriving at m_SpeedAtInteractionPosition's share of the
    // maximum (below 0 the current speed's), cruising at the maximum; the sight and its up (exact
    // after the orientation's slerp), the look
    f32 ratio = template_->approachSpeedRatio();  // vt+0x64
    if (ratio < 0.0f) ratio = a.maxSpeed() <= 0.0001f ? 0.0f : a.speed() / a.maxSpeed();
    EntityCommand cmd;
    CommandSpeed arrive;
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
        const Gear::Vec3 o = a.object->posGet();
        Gear::Vec3 dir{pos.x - o.x, pos.y - o.y, 0.0f};
        if (nonNull(dir)) {
            const f32 n = 1.0f / std::sqrt(dir.y * dir.y + dir.x * dir.x);
            dir = {n * dir.x, n * dir.y, n * 0.0f};
        } else {
            dir = sight;
        }

        const Gear::Vec3 prev{pos.x - dir.x, pos.y - dir.y, pos.z - dir.z};
        const Gear::Vec3 next{sight.x + pos.x, sight.y + pos.y, sight.z + pos.z};
        arrived = a.reachedOnPath(prev, pos, next, up, ratio * 0.1f);  // 0x102564B0
    }

    if (!arrived) return false;
    a.puppetPlace(false, true, cut);  // vt+0xB0: the puppet placed at the actor
    if (!a.facing(sight, 0.017453292f)) {  // vt+0xEC, 0x3C8F4730
        a.object->sightBankingSet(&sight, &up);  // vt+0x30
        if (puppet) puppet->keptSightSet(sight);    // +0xD4
    }

    return true;
}

void BehaviourInteraction::teleport(Gear::Mat4& frame) {
    // 0x101049C0's teleport branch: the point's two sphere sweeps (0x10062230 / 0x10064DA0) stop the
    // actor at an obstacle on the way in, then place its feet on the ground. World/context 0, one
    // hit, query mask 0x1002; the DLL does not exclude the corpse or the player. The actor is placed
    // (0x1025C8C0: not still, not cut) and the frame's position is the swept one.
    PlayableActor& a = *actor_;
    physics::Interface& physics = *g_physics_Interface;
    Gear::Vec3 pos{frame.m[12], frame.m[13], frame.m[14]};
    auto* params = physics.queryParamsNew();
    auto* sweep = physics.sphereSweepNew();

    params->queryMaskSet(0x1002, 0);
    auto cast = [&](f32 radius, Gear::Vec3 origin, Gear::Vec3 delta, f32& distance) {
        sweep->set(radius, &origin, &delta);
        sweep->commit();
        params->commit();
        auto* result = physics.castSphereSweepWorld(0, physics.worldGet(0), sweep, 1, params);
        physics.queriesRun(0);
        bool hit = false;
        if (result && result->countGet()) {
            if (const auto* first = result->hitGet(0)) {
                distance = first->distance;
                hit = true;
            }
        }

        if (result) physics.resultRelease(result);
        return hit;
    };

    const Gear::Vec3 from = a.object->posGet();
    const Gear::Vec3 delta = pos - from;
    f32 distance;

    if (std::fabs(delta.x) > 1e-07f || std::fabs(delta.y) > 1e-07f || std::fabs(delta.z) > 1e-07f) {
        const f32 length = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
        const Gear::Vec3 direction = delta * (1.0f / length);
        if (cast(0.3f, {from.x, from.y, from.z + 1.0f}, delta, distance)) pos = from + direction * distance;
    }

    if (cast(0.2f, {pos.x, pos.y, pos.z + 1.0f}, {0.0f, 0.0f, -2.0f}, distance))
        pos.z = (pos.z + 1.0f) - (distance + 0.2f);
    physics.queryParamsRelease(params);
    physics.sphereSweepRelease(sweep);
    loot_trace::line("interaction walk-in: from %.3f,%.3f,%.3f to %.3f,%.3f,%.3f (the template's point %.3f,%.3f,%.3f)",
                     f64(from.x), f64(from.y), f64(from.z), f64(pos.x), f64(pos.y), f64(pos.z),
                     f64(template_->point().x), f64(template_->point().y), f64(template_->point().z));
    frame.m[12] = pos.x;
    frame.m[13] = pos.y;
    frame.m[14] = pos.z;
    a.placeAt(pos, {frame.m[4], frame.m[5], frame.m[6]}, {frame.m[8], frame.m[9], frame.m[10]}, false, false,
              template_->needToResetAimOrientation(), false);
}

i32 BehaviourInteraction::update(f32 dt, bool abort) {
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
                         f64(a.object->posGet().z), f64(a.fallReference()));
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
                                 state_ == 2 ? "DONE" : "waiting", generic_, f64(a.object->posGet().z),
                                 f64(a.fallReference()), template_->inUse() ? 1 : 0, template_->enabled() ? 1 : 0);
                if (DRCManager* drc = DRCManager::instance()) drc->lootTrace("while the interaction waits");
            }
        }
    }

    if (state_ == 2) return kDone;
    return abort ? kAborted : kRunning;
}

void BehaviourInteraction::viewMode(bool on) {
    // 0x100F6450: the puppet's view mode 2 while on (vt+0x1C8, 0.2 s), 0 after
    if (viewMode_ == on) return;
    viewMode_ = on;
    if (HumanPuppet* p = actor_->puppet()) p->viewModeSet(on ? 2 : 0, 0.2f);
}

void BehaviourInteraction::exit(bool aborted) {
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
            if (MDF* md = g_AIFunctionTable->WOR_MDFGetByID(0x28, id)) g_AIFunctionTable->MDF_ControlApplySet(md, 0);
    p = a.puppet();
    if (p) p->softColGet()->excludedSet(0, 6);
    if (template_) {
        const i32 action = template_->genericAction();  // vt+0xB0
        if (action == 0x1000008 || action == 0x1000009) a.interactionFrameRestore();
    }

    if (viewMode_ && p) p->viewModeSet(0, 0.2f);
}

void BehaviourExtractVirucide::enter(bool resumed) {
    BehaviourInteraction::enter(resumed);
    if (InteractiveTemplate* t = interactionTemplate())
        if (DRCManager* drc = DRCManager::instance()) drc->mashingOpen(doctor_ ? 2 : 3, t->object);
}

void BehaviourExtractVirucide::exit(bool aborted) {
    BehaviourInteraction::exit(aborted);
    if (aborted)
        if (DRCManager* drc = DRCManager::instance()) drc->mashingClose();
}

namespace {

constexpr i32 kSearchStart = 0x14A, kSearch = 0x14B, kSearchEnd = 0x14C;  // 330, 331, 332
constexpr u32 kBagBone = 0x9BD6CFAB;  // the bag's bone (the ladder's SnapBox1's hash)

// The actor's first-person puppet (+0xBC's vt+0x94(0))
Puppet* firstPuppet(PlayableActor& a) { return a.puppet() ? a.puppet()->puppetOfKind(0) : nullptr; }

// Its object's Shape_Manager's part 8 (0x100717C0 → 0x1027B7F0)
void bodyPart8Show(PlayableActor& a, bool show) {
    Puppet* p = firstPuppet(a);
    if (!p || !p->object) return;
    if (Shape_Manager* shapes = instanceOf<Shape_Manager>(p->object)) shapes->partsShow(8, show);
}

}  // namespace

std::unique_ptr<Behaviour> behaviourBackpackMake() { return std::make_unique<BehaviourBackpack>(); }

void BehaviourBackpack::enter(bool) {
    // 0x100F6CC0
    actor_->lowerWeapon(1.0f);  // 0x100E5A40(1)
    bag_ = nullptr;
    bagLink_ = -1;
    state_ = 0;
}

i32 BehaviourBackpack::update(f32, bool abort) {
    // 0x100FADD0
    DRCManager* drc = DRCManager::instance();
    if (!drc) return kFailed;
    i32 result = kRunning;
    if (abort) {
        drc->groupOneCurrentClear();  // 0x102AAB50
        result = kAborted;
    }

    PlayableActor& a = *actor_;
    HumanPuppet* puppet = a.puppet();  // +0xBC
    CAM_PlayableActorCamera* cam = a.camera();  // +0xBC4

    switch (state_) {
        case 0:
            if (a.loweredOrNone()) {  // 0x100E6D30
                // The camera's third person (0x10193610) with 0x100F5290's parameters: the custom
                // camera (mode 5) on the actor's object (+0x1C), its action set 0 (the actions 1 to
                // 4), the identity matrix (DAT_1035C090), no blend times, the focal −1 (the
                // camera's m_CustomCam_Focale), the flags 1, 1, 1 (the lag follows the pad)
                if (cam) {
                    cam->thirdPersonRequest(
                        camModeParamsCustom(a.object, 0, Gear::Mat4{}, 0.0f, 0.0f, -1.0f, true, true, true));
                    cam->limitsSet(-1.0f, 1.0f, -1.0f, 1.0f);  // +0x154..+0x160
                }

                if (puppet) puppet->playAction(kSearchStart, false, false, 0);  // 0x1025BF60
                state_ = 1;

                // (0x100F4F50: the parameters' object reference let go)
                return result;
            }

            if (!drc->inventoryShown()) {  // (0x1002FC80, 0x102ABDD0)
                state_ = 4;
                return result;
            }

            break;
        case 1: {
            // The bag, once a third-person puppet exists (+0xBC's vt+0x94(2): the views' set-up,
            // 0x100E47B0, made the actor's puppet the third person's for the kneel): its main
            // puppet's (vt+0x94(0)) backpack object (vt+0x1B8, m_BackpackTemplate's copy,
            // GPE_BackPack.obj) rendered (OBJ_ControlRenderSet) and linked to its bone 0x9BD6CFAB
            // (0x10272150), kept (+0xC, 0x1000B810); the outfit's backpack part off
            if (!bag_ && puppet && puppet->puppetOfKind(2))
                if (auto* main = dynamic_cast<HumanPuppet*>(puppet->puppetOfKind(0)))
                    if (OBJ* b = main->backpackObject()) {
                        g_AIFunctionTable->OBJ_ControlRenderSet(b, 1);
                        bagLink_ = main->boneLink(b, kBagBone, nullptr);
                        bag_ = b;
                    }
            bodyPart8Show(a, false);
            const i32 cur = puppet ? puppet->actions().action() : -1;  // +0xE8
            if (!drc->inventoryShown()) {
                f32 ratio = 1.0f;
                if (cur == kSearchStart)
                    if (Puppet* p = firstPuppet(a)) ratio = p->actions().nodeRatio(-1);  // 0x10273260
                if (puppet) puppet->playAction(kSearchEnd, false, false, 0);
                ratio = 1.0f - ratio;
                if (0.8f - ratio < 0.0f) ratio = 0.8f;
                if (Puppet* p = firstPuppet(a)) p->actions().ratioSet(ratio);  // 0x10273610
                state_ = 3;

                return result;
            }

            if (cur == kSearchStart && puppet && puppet->actions().notPlaying(kSearchStart)) {  // 0x1025BE80
                puppet->playAction(kSearch, false, false, 0);
                state_ = 2;
                return result;
            }

            break;
        }
        case 2:
            if (!drc->inventoryShown()) {
                if (puppet) puppet->playAction(kSearchEnd, false, false, 0);
                state_ = 3;
                if (cam) cam->flag1EDSet(false);  // +0x1ED
                return result;
            }

            break;
        case 3: {
            if (!puppet || puppet->actions().action() != kSearchEnd) {
                if (cam) cam->firstPersonRequest(true);  // 0x101935F0(1)
                state_ = 4;
                return result;
            }

            Puppet* p = firstPuppet(a);
            if (p && 0.7f < p->actions().nodeRatio(-1)) {
                if (cam) cam->firstPersonRequest(false);  // 0x101935F0(0)
                bagRelease(a);
                bodyPart8Show(a, true);
                state_ = 4;
            }

            break;
        }
        case 4:
            if (result != kAborted && cam && cam->blend() == 0.0f) return kDone;  // (+0x38)
            break;
        default:
            break;
    }

    return result;
}

void BehaviourBackpack::bagRelease(PlayableActor& a) {
    // 0x100FADD0's state 3 and 0x100F8E00: the bag (+0xC, while it's there) hidden
    // (OBJ_ControlRenderSet 0), its link undone on the main puppet (0x102722D0) and let go
    if (!bag_) return;
    g_AIFunctionTable->OBJ_ControlRenderSet(bag_, 0);
    if (bagLink_ != -1)
        if (Puppet* p = firstPuppet(a)) p->boneUnlink(bagLink_);
    bag_ = nullptr;
}

void BehaviourBackpack::exit(bool aborted) {
    // 0x100F8E00
    PlayableActor& a = *actor_;
    bagRelease(a);
    if (aborted)
        if (DRCManager* drc = DRCManager::instance()) drc->closeAsk();  // 0x102ACC00
    a.raiseWeapon(true);  // 0x100E5870(1)
    if (CAM_PlayableActorCamera* cam = a.camera()) cam->firstPersonRequest(true);  // 0x101935F0(1)

    // Not aborted: the actor's puppet's kind 0 (vt+0x94(0): still the third person's, which the
    // first person takes the look from when it's swapped back, stateFrom) looks along its object's
    // sight and banking (vt+0x2C, vt+0x34), level (pitch 0: vt+0x108)
    if (!aborted)
        if (Puppet* p = firstPuppet(a); p && p->object)
            if (auto* human = dynamic_cast<HumanPuppet*>(p))
                human->lookSet(p->object->sightGet(), p->object->bankingGet(), 0.0f);
}

namespace {

// The puppet's actions (the first-person kit's: 350 Scanner_TakeOut, 351 Scanner_Loop, 354 / 355
// Scanner_TurnLeft / Right, 356 / 357 their _2)
constexpr i32 kTakeOut = 0x15E, kLoop = 0x15F, kScary = 0x161, kTurnLeft = 0x162, kTurnRight = 0x163,
              kTurnLeft2 = 0x164, kTurnRight2 = 0x165;

constexpr Gear::Vec3 kUp{0.0f, 0.0f, 1.0f};  // DAT_1035C0E8

APPAim* scanner() {
    DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<APPAim*>(drc->applicationAt(DRCManager::kAim)) : nullptr;  // 0x1002FC80(0x12)
}

}  // namespace

std::unique_ptr<Behaviour> behaviourScannerMake() { return std::make_unique<BehaviourScanner>(); }

void BehaviourScanner::modelUnlink() {
    // (+0xC, its puppet's object +0x10 resolved and that object's puppet, 0x10140E70)
    if (link_ == -1) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* o = linked_ ? ai.SCR_ObjRefResolve(linked_) : nullptr;
    Puppet* p = o ? instanceOf<Puppet>(o) : nullptr;

    if (!p) return;

    // 0x102722D0: the link undone when it exists (TBL_LinkExists, TBL_LinkDestroy), −1
    if (MDF* table = p->table(); table && ai.TBL_LinkExists(table, link_) != 0) ai.TBL_LinkDestroy(table, link_);
    link_ = -1;
    if (APPAim* s = scanner())
        if (OBJ* model = s->scannerObject()) model->controlRenderSet(false);
}

bool BehaviourScanner::keyHeld(const PlayableActor& a) {
    // 0x100E2350
    const PlayerManager* in = a.manager();

    // The Fly cheat's combination (LB and RB, action 1) answers "not held" first (0x100DD180, 0x101242A0)
    if (cheatFlyHeld(in)) return false;
    const HumanPuppet* p = a.puppet();
    if (!p || !p->onGround()) return false;  // (vt+0xCC)

    return in && in->held(action::Scanner);
}

void BehaviourScanner::enter(bool resumed) {
    // 0x100F8050
    if (resumed) {
        state_ = 3;
        timer_ = 0.0f;
        return;
    }

    link_ = -1;
    linked_ = nullptr;
    PlayableActor& a = *actor_;
    a.lowerWeapon(1.0f);         // 0x100E5A40(1)
    a.scannerRaisedSet(true);    // +0xCAE
    if (HumanPuppet* p = a.puppet())
        if (Puppet* k = p->puppetOfKind(1)) k->categorySet(5);  // (+0xBC vt+0x94(1), vt+0x120(5))
    a.setGait(2);                // 0x100E0780(2)
    aim_ = owner_->object->sightGet();  // (the object's vt+0x2C)
    a.interactionsAllow(false);  // +0xF60
    a.weaponFlagsSet(2);         // +0xDE8 |= 2, the prompt (0x100E6330)
    state_ = 0;
    timer_ = 0.0f;
}

i32 BehaviourScanner::update(f32 dt, bool abort) {
    // 0x10102830
#pragma clang fp contract(off)
    PlayableActor& a = *actor_;
    HumanPuppet* puppet = a.puppet();  // +0xBC
    const CAM_PlayableActorCamera* cam = a.camera();
    DRCManager* drc = DRCManager::instance();
    i32 result = kRunning;

    // The camera's blend (+0xBC4's +0x38) over: the scanner may be let down
    const bool camSettled = !cam || cam->blend() == 0.0f;
    switch (state_) {
        case 0:
            // The weapon down (0x100E6D30): released with the camera settled, done; else the
            // scanner opened (0x102ACAF0) and the pad raised (350, 0x1025BF60(350, 0, 1)), state 1
            if (!a.loweredOrNone()) break;
            if ((!a.scannerRaised() || !keyHeld(a)) && camSettled) {
                result = kDone;
                break;
            }

            if (drc) drc->scannerOpen();
            if (puppet) puppet->playAction(kTakeOut, false, true, 0);
            state_ = 1;
            break;
        case 1: {
            // Once, with the third-person puppet (+0xBC's vt+0x94(2)): the scanner's model
            // (m_scannerObject, GPE_DRC.obj) linked to its table on the bone 0x9820BF06 at no offset
            // (0x10272150: TBL_LinkCreate, TBL_LinkOffsetSet with the identity, DAT_1035C090), the
            // puppet's object kept (+0x10, OBJ_ObjRefGet) and the model rendered (vt+0x74(1))
            if (link_ == -1)
                if (Puppet* third = puppet ? puppet->puppetOfKind(2) : nullptr)
                    if (APPAim* s = scanner()) {
                        OBJ* model = s->scannerObject();
                        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
                        if (MDF* table = third->table()) {
                            link_ = i32(ai.TBL_LinkCreate(table, i64(0x9820BF06u), model));
                            const Gear::Mat4 identity;
                            ai.TBL_LinkOffsetSet(table, link_, &identity);
                        }

                        linked_ = third->object ? ai.OBJ_ObjRefGet(third->object) : nullptr;
                        if (model) model->controlRenderSet(true);
                    }

            // The scanner's sight (0x101D7F00: its view's +0x1FC) kept (+0x14)
            if (APPAim* s = scanner(); s && s->object) aim_ = s->object->sightGet();
            Puppet* first = puppet ? puppet->puppetOfKind(0) : nullptr;  // (+0xBC vt+0x94(0))
            const Gear::Vec3 sight = first && first->object ? first->object->sightGet() : owner_->object->sightGet();

            if ((!a.scannerRaised() || !keyHeld(a)) && camSettled) {
                // Released: state 2
                timer_ = 0.0f;
                state_ = 2;
            } else {
                // The pad's turns toward the scanner's sight: the loop's blend within 1.3 rad (its
                // weights, vt+0x13C), else 354 / 355; after the take-out, the loop; a turn over (or past 0.95 of it and still
                // more than 1 rad off): the loop, or 356 / 357
                const i32 cur = puppet ? puppet->actions().action() : -1;  // (+0xE8)
                const f32 angle = signedAngle({sight.x, sight.y, 0.0f}, {aim_.x, aim_.y, 0.0f}, kUp);  // 0x10300540
                switch (cur) {
                    case kLoop:
                        if (1.3f < angle) {
                            puppet->playAction(kTurnLeft, false, true, 0);
                        } else if (angle < -1.3f) {
                            puppet->playAction(kTurnRight, false, true, 0);
                        } else if (Puppet* f = puppet->puppetOfKind(0)) {
                            // 0x10102830: within 1.3 rad the loop's tree variables (vt+0x13C on the
                            // first person, action 351) lean to the side the scanner's sight is on:
                            // 0 and 1 for a turn to the left (angle / 1.3, 1 - that), 1 and 2 for the
                            // right (1 - |angle| / 1.3, |angle| / 1.3), then 3..7 fixed. A kit action
                            // without that tree takes none of them (Puppet::actionVariableSet)
                            const f32 lean = std::fabs(angle) * 0.7692308f;  // DAT 1 / 1.3
                            f32 right = 0.0f;
                            if (0.0f <= angle) {
                                f->actionVariableSet(kLoop, 0, lean);
                                f->actionVariableSet(kLoop, 1, 1.0f - lean);
                            } else {
                                right = lean;
                                f->actionVariableSet(kLoop, 0, 0.0f);
                                f->actionVariableSet(kLoop, 1, 1.0f - right);
                            }

                            f->actionVariableSet(kLoop, 2, right);
                            f->actionVariableSet(kLoop, 3, 0.0f);
                            f->actionVariableSet(kLoop, 4, 1.0f);
                            f->actionVariableSet(kLoop, 5, 0.0f);
                            f->actionVariableSet(kLoop, 6, 1.0f);
                            f->actionVariableSet(kLoop, 7, 0.0f);
                        }

                        break;
                    case kScary:
                        break;
                    case kTurnLeft:
                    case kTurnRight:
                    case kTurnLeft2:
                    case kTurnRight2:
                        if (puppet->actions().notPlaying(cur)) {  // 0x1025BE80
                            puppet->playAction(kLoop, false, false, 0);
                        } else if (Puppet* f = puppet->puppetOfKind(0); f && 0.95f < f->actions().nodeRatio(cur)) {
                            const f32 again = signedAngle({sight.x, sight.y, 0.0f}, {aim_.x, aim_.y, 0.0f}, kUp);
                            if (1.0f < again)
                                puppet->playAction(kTurnLeft2, false, true, 0);
                            else if (again < -1.0f)
                                puppet->playAction(kTurnRight2, false, true, 0);
                        }

                        break;
                    default:
                        if (puppet && !puppet->actions().pending(kTakeOut) && puppet->actions().notPlaying(kTakeOut))
                            puppet->playAction(kLoop, false, false, 0);  // 0x1025BEC0, 0x1025BE80
                        break;
                }
            }

            // The command: the body's sight kept, the look along the scanner's (0x1000CBA0, 0x1025A4C0
            // twice, 0x1025B880)
            EntityCommand c;
            c.sight.direction(sight);
            c.look.direction(aim_);
            a.commandSubmit(c);

            break;
        }
        case 2: {
            // Released: within 0.3 s the key again (with the scanner raised): back to the take-out at
            // what the take-in left (0x10273260, 0x10273610), state 1; past it the camera's first
            // person (0x101935F0(0)), state 3
            timer_ = dt + timer_;
            if (timer_ <= 0.3f) {
                if (a.scannerRaised() && keyHeld(a)) {
                    Puppet* f = puppet ? puppet->puppetOfKind(0) : nullptr;
                    const f32 r = f ? f->actions().nodeRatio(-1) : 0.0f;
                    if (puppet) puppet->playAction(kTakeOut, false, true, 0);
                    if (f) f->actions().ratioSet(1.0f - r);
                    state_ = 1;
                    timer_ = 0.0f;
                }
            } else {
                if (CAM_PlayableActorCamera* c = a.camera()) c->firstPersonRequest(false);
                state_ = 3;
            }

            break;
        }
        case 3: {
            // Lowered: the scanner's model unlinked from the puppet it was linked to (+0x10 resolved,
            // its AI 0x10140E70; 0x102722D0) and hidden (vt+0x74(0)); the body turned to the scanner's
            // horizontal sight (0x1025C8C0 with it, look and cut) and the command along it (exact); done
            modelUnlink();
            Gear::Vec3 h{aim_.x, aim_.y, 0.0f};
            if (1e-07f < std::fabs(h.x) || 1e-07f < std::fabs(h.y)) {
                const f32 inv = 1.0f / std::sqrt(h.x * h.x + h.y * h.y);
                h = {h.x * inv, h.y * inv, inv * 0.0f};
                a.placeAt(owner_->object->posGet(), h, Gear::Vec3{0.0f, 0.0f, 1.0f}, false, false, true, true);
                EntityCommand c;
                c.sight.direction(h);
                c.sight.exact = true;
                c.look.direction(aim_);
                a.commandSubmit(c);
            }

            result = kDone;
            break;
        }
        default:
            break;
    }

    // Aborted, or the pad jammed (the DRC manager's +0x660): 3
    if (abort || (drc && drc->jammed())) result = kAborted;
    return result;
}

void BehaviourScanner::exit(bool) {
    // 0x100F9FB0
    PlayableActor& a = *actor_;
    if (DRCManager* drc = DRCManager::instance()) drc->scannerClose();  // 0x102ACDC0
    a.scannerRaisedSet(false);  // +0xCAE
    a.weaponFlagsClear(2);      // +0xDE8's 2 (0x100E6330)
    a.interactionsAllow(true);  // +0xF60
    if (HumanPuppet* p = a.puppet()) {
        // The puppets of kinds 1 and 2 back to category 0 from 5 (0x102720B0, vt+0x120)
        for (int kind : {1, 2})
            if (Puppet* k = p->puppetOfKind(kind); k && k->category(5)) k->categorySet(0);
        if (p->gait() == 2) a.setGait(0);  // (vt+0x90 -> vt+0x1A4; 0x100E0780(0))
    }

    // The scanner's model unlinked (0x102722D0) and its render off (m_scannerObject vt+0x74(0))
    modelUnlink();
    a.raiseWeapon(true);  // 0x100E5870(1)
    if (CAM_PlayableActorCamera* c = a.camera()) c->firstPersonRequest(false);  // 0x101935F0(0)
}

void BehaviourPlayerAction::enter(bool) {
    // 0x100F8170: the weapon put away at once (the actor's vt+0x12C, then 0x100E5A40(-1): a
    // non-positive speed calls the lowering's end 0x100E62B0 directly), then the actor's
    // 0x1025BF60(+8, 0, 0): the action on its puppet (vt+0x128)
    if (actor_) actor_->lowerWeapon(-1.0f);
    if (Puppet* p = owner_ ? owner_->puppet() : nullptr) p->playAction(action_, false, false, 0);
}

i32 BehaviourPlayerAction::update(f32, bool abort) {
    // 0x10103090: done once the actor's 0x1025BE80(+8) finds the action over (its puppet's
    // 0x10273350; done without a puppet); else running, or aborted when asked
    const Puppet* p = owner_ ? owner_->puppet() : nullptr;
    if (!p || p->actions().notPlaying(action_)) return kDone;

    return abort ? kAborted : kRunning;
}

void BehaviourPlayerAction::exit(bool aborted) {
    // 0x100FA1C0: aborted, the action stopped (0x1025BFC0); the weapon raised with behaviour 0x48
    // (vt+0x12C, then 0x100E5870(1)). For action 500 with the player manager: the award manager's
    // award 6 (0x102B12E0(6, 1) on the game manager's +0x6C) and 0x1019F8A0, an empty function.
    // The award also runs when this action is aborted.
    if (aborted)
        if (Puppet* p = owner_ ? owner_->puppet() : nullptr) p->stopAction(action_);
    if (actor_) actor_->raiseWeapon(true);
    if (action_ == 500 && PlayerManager::instance())
        if (AchievementManager* manager = AchievementManager::instance()) manager->award(6);
}

}  // namespace Rabbids
