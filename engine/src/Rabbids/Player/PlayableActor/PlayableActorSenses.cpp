#include <algorithm>
#include <cmath>

#include "Rabbids/Behaviours/Player/PlayerTraversal.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Behaviours/Player/PlayerFinishHim.h"
#include "Rabbids/Behaviours/Player/PlayerInteraction.h"
#include "Rabbids/Behaviours/Player/PlayerWeapons.h"
#include "Rabbids/Gameplay/MountedWeapon.h"
#include "Rabbids/Behaviours/Player/PlayerPosture.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"
#include "Rabbids/Gameplay/Interactive/InteractiveTemplate.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Gameplay/Traversal/obstacle_low.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Gameplay/Traversal/slide_area.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/Flow/cheat_gate.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"

// PlayableActorSenses (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayableActorSenses.cpp     (no class of its own)
//   PlayableActorSenses.cpp         (no class of its own)

namespace Rabbids {

// rabbids::PlayableActor's interactions (docs/player.md, Interactions): the start of a template's
// use, the current interaction, whether the manager may select for the actor.
namespace {
// 0x100D8E20: the object's first AI instance (OBJ_MDFGet, class 0x45) of class rabbids::Ladder
Ladder* ladderOf(OBJ* o) {
    if (!o) return nullptr;
    for (i64 i = 0;; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, i);
        if (!m) return nullptr;
        if (auto* l = dynamic_cast<Ladder*>(g_ai_EngineInterface->modelGet(m))) return l;
    }
}
}  // namespace

void PlayableActor::startInteraction(InteractiveTemplate* t) {
    // 0x100E0190: by the template's type (+0x30). The behaviour started directly, its handle kept
    // (+0xE44), the template the current one (+0xE40)
    if (!t) return;
    BehaviourHandle h;
    switch (t->type()) {
        case 4: {
            // An ObstacleLow: behaviour 0x4B (0x100D8650) on the object's AI instance of that
            // class (0x100D8F60, the template itself here)
            auto* o = static_cast<ObstacleLow*>(t);
            startDirect(h, std::make_unique<BehaviourObstacle>(o));

            break;
        }
        case 3: {
            // A SlideArea: behaviour 0x49 (0x100D88D0) on the object's AI instance of that class
            // (0x100D90A0, the template itself here)
            auto* s = static_cast<SlideArea*>(t);
            startDirect(h, std::make_unique<BehaviourSlide>(s));

            break;
        }
        case 1: {
            // A ladder's callback: behaviour 0x44 (0x100D8610) with the ladder and the callback when
            // the ladder is unfolded (its top callback's vt+0xA0, 0x100E0730), else the walk-in 0x34
            // (0x100D8980, 0x100E27C0: a type 3's top, whose use unfolds it)
            Ladder* l = ladderOf(t->object);
            if (!l) break;
            if (l->up().reachPosition())
                startDirect(h, std::make_unique<BehaviourLadder>(l, static_cast<InteractiveCallback*>(t)));
            else
                startDirect(h, std::make_unique<BehaviourInteraction>(t));

            break;
        }
        case 5: {
            // A door lock's callback (a commode's): behaviour 0x4C (0x100D8890) with the door's
            // first commode (0x100DF3C0 on the AI of class rabbids::Door of the template's object,
            // 0x100A6800) and the template
            Door* d = t->object ? instanceOf<Door>(t->object) : nullptr;
            DoorBlocker* l = d ? d->commode() : nullptr;
            if (!l) break;
            startDirect(h, std::make_unique<BehaviourCommode>(l, static_cast<InteractiveCallback*>(t)));

            break;
        }
        case 6: {
            // A zombie's finishing blow (its m_finishHimCallback): behaviour 0x53 (0x100D87F0: the
            // actor's table's, or the class 0x1031AC84) with the template (0x100E2770)
            std::unique_ptr<Behaviour> made = playerBehaviourTable().create(0x53);
            std::unique_ptr<BehaviourFinishHim> b;
            if (auto* f = dynamic_cast<BehaviourFinishHim*>(made.get())) {
                made.release();
                b.reset(f);
            } else {
                b = std::make_unique<BehaviourFinishHim>();
            }

            b->templateSet(t);
            startDirect(h, std::move(b));
            break;
        }
        case 8: {
            // 0x100E0190: a mounted gun enters 0x5B; an occupied/unavailable one uses 0x34.
            MountedWeapon* gun = instanceOf<MountedWeapon>(t->object);
            if (gun && canDo(0x5B, true) && !isRunning(0x5B))
                startDirect(h, std::make_unique<BehaviourMountedWeapon>(t, gun));
            else
                startDirect(h, std::make_unique<BehaviourInteraction>(t));

            break;
        }
        case 7: {
            // 0x100E0190 → 0x100D8790 / 0x100E2710: extraction, with the zombie's doctor flag.
            const auto* zombie = t->object ? instanceOf<BunnyActor>(t->object) : nullptr;
            startDirect(h, std::make_unique<BehaviourExtractVirucide>(t, zombie && zombie->d2e()));
            break;
        }
        default:
            // A crouch area's type 2, a door's callback (0) and the others: 0x34 (0x100D8980), or
            // 0x35 (0x100D89E0) with the template's vt+0xE8, the template set on it (0x100E27C0)
            if (!t->interaction35())
                startDirect(h, std::make_unique<BehaviourInteraction>(t));
            else
                startDirect(h, std::make_unique<BehaviourInteraction35>(t));

            break;
    }

    interaction_.assign(h.record());  // 0x100942F0
    currentTemplate_ = t;
    currentTemplateLife_ = t ? t->life() : std::weak_ptr<const char>();
}

InteractiveTemplate* PlayableActor::currentInteraction() {
    // 0x100E00D0: the template while its behaviour hasn't ended for good (0x100DC160 ->
    // 0x1025D6A0); else the handle let go, none (+0xE40 stays)
    if (!interaction_.null() && !interaction_.endedForGood()) return currentTemplate_;
    interaction_.release();

    return nullptr;
}

bool PlayableActor::canSelectInteraction() {
    // 0x100DD070 (no DRC app 7: no DRC); the paired action 0x3D (BehaviourPairedPlayer) or the backpack's 0x43
    // (BehaviourBackpack) running holds the choice back
    if (isRunning(0x3D) || isRunning(0x43)) return false;
    if (!interactionsAllowed_) return false;

    return currentInteraction() == nullptr;
}

// rabbids::PlayableActor's controller input (the move 0x100EEBC0 and the look 0x100EFA70), the
// walk's and the run's commands (0x100F5A50, 0x100F6020) and the arrival tests the behaviours use.
// docs/player.md, Movement and Behaviours.
namespace {
constexpr Gear::Vec3 kY{0, 1, 0}, kZ{0, 0, 1};  // DAT_1035C0DC / C0E8

// The walk's and the run's sight and look (0x100F5A50 / 0x100F6020): the body turned by the yaw
// input (cos / sin on its X and Y axes), the look taken into the body's frame (the matrix's
// transpose, 0x100246B0), pitched by the pitch input about X (FUN_10301500), and back through the
// turned axes, normalised. Both are exact.
void turnCommand(EntityCommand& c, const Gear::Mat4& m, Gear::Vec3 look, f32 yaw, f32 pitch) {
    const f32* r = m.m;
    Gear::Vec3 l{r[1] * look.y + r[0] * look.x + r[2] * look.z, r[5] * look.y + r[4] * look.x + r[6] * look.z,
                 r[9] * look.y + r[8] * look.x + r[10] * look.z};
    const f32 cy = std::cos(yaw), sy = std::sin(yaw);
    const Gear::Vec3 x{r[4] * sy + r[0] * cy, r[5] * sy + r[1] * cy, r[6] * sy + r[2] * cy};
    const Gear::Vec3 y{r[4] * cy - r[0] * sy, r[5] * cy - r[1] * sy, r[6] * cy - r[2] * sy};
    const Gear::Vec3 z{r[8], r[9], r[10]};

    c.sight.direction(y);
    c.sight.exact = true;  // +0x80
    l = rotateCW(l, pitch * -1.0f, {1, 0, 0});
    const Gear::Vec3 w{y.x * l.y + x.x * l.x + z.x * l.z, y.y * l.y + x.y * l.x + z.y * l.z,
                       y.z * l.y + x.z * l.x + z.z * l.z};
    const f32 n = 1.0f / std::sqrt((w.y * w.y + w.x * w.x) + w.z * w.z);

    c.look.direction({w.x * n, w.y * n, w.z * n});
    c.look.exact = true;  // +0xB4
}

// The move part: stay for a zero move (0x1025A5D0), else a relative move at its length
void moveCommand(EntityCommand& c, Gear::Vec3 v) {
    if (v.x == 0.0f && v.y == 0.0f && v.z == 0.0f) {
        c.stay();
    } else {
        c.relativeMove(v);
        c.speed.value1(std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z));
    }
}
}  // namespace

void PlayableActor::walkCommand() {
    // 0x100F5A50. (The controller's modes 3 and 4, +0x1A0, take the yaw and pitch from a pad's
    // stick or from +0x198 / +0x19C: not the keyboard and mouse.)
    EntityCommand c;
    Gear::Vec3 v = moveVelocity_;  // +0x864
    if (isRunning(0x46)) v = v * m_Crouch_SpeedFactor;  // Crouched: × m_Crouch_SpeedFactor (+0x8E4)
    moveCommand(c, v);
    Gear::Mat4 m;
    object->matrixGetM44(&m);  // vt+0x3C
    const Gear::Vec3 look = puppet_ ? puppet()->look() : Gear::Vec3{m.m[4], m.m[5], m.m[6]};
    turnCommand(c, m, look, yaw_, pitch_);
    c.f50 = 2;
    commandSubmit(c);
}

void PlayableActor::runCommand() {
    // 0x100F6020: the walk's, without the crouch's factor (the sight before the move)
    EntityCommand c;
    Gear::Mat4 m;
    object->matrixGetM44(&m);
    const Gear::Vec3 look = puppet_ ? puppet()->look() : Gear::Vec3{m.m[4], m.m[5], m.m[6]};
    turnCommand(c, m, look, yaw_, pitch_);
    moveCommand(c, moveVelocity_);
    c.f50 = 2;
    commandSubmit(c);
}

Gear::Vec3 PlayableActor::eye() const {
    // vt+0x5C (0x100534E0): the puppet's vt+0xF0, its cached CamProp1 position (+0x708); the
    // object's position without one
    if (!puppet_) return object->posGet();
    const Gear::Mat4& h = puppet()->headFrameCached();

    return {h.m[12], h.m[13], h.m[14]};
}

f32 PlayableActor::maxSpeed() const { return puppet_ ? puppet()->maxSpeed() : 0.0f; }

void PlayableActor::moveInput(f32 dt, const ControlInput& in) {
    // 0x100EEBC0 (its first argument, 1 from the explore state and state 8: may run). The stick is in
    // the body's frame: x right, y forward.
    HumanPuppet& puppet = *this->puppet();
    const bool canRun = true;
    const MoveTweakData& tw = tweak_;
    const bool canMove = true;   // FUN_100F38C0

    // FUN_100EC380: the Fly cheat's combination (0x100DD180: action 1, LB and RB, with m_CheatMode_Fly) blocks
    // the run and the U-turn while it is held and, every frame, tells the first-person puppet (vt+0xDC, 0x10072530)
    // whether the steering runs unbound: 3D, without the DYN. Its selector over the Cheat menu's list of objects
    // (+0x64: three lines of text and a teleport to the chosen one) has no list to show, nothing fills it
    // (docs/debug_features.md, Fly); with the flag off the whole function is the one false and a vt+0xDC(0) that
    // finds nothing to undo
    const bool blocked = cheatFlyHeld(manager());
    if (HumanPuppet* first = static_cast<HumanPuppet*>(puppet.puppetOfKind(0)))
        if (blocked || first->unbound()) first->unboundSet(blocked);
    const bool runAllowed = canRun && !blocked;
    rawStick_ = {};
    Gear::Vec3 v = in.stick;

    // 0x100E3290 (m_MoveTweaks' CalibrationCurve, profile 0: none in PC_Actor.reflx, so 1)
    const f32 calibration = calibrationFactor(tweak_.calibration, v);
    v = {v.x * calibration, v.y * calibration, v.z * calibration};
    if (!canMove) {
        v = {};
    } else {
        rawStick_ = v;
        if (std::fabs(v.x) < 0.2f) v.x = 0;
        if (std::fabs(v.y) < 0.2f) v.y = 0;
    }

    // The stick's angle from the X axis, folded into 0..90°, through the axis conversion curve
    // (it pulls the stick toward the nearest axis), unfolded
    const f32 len0 = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const Gear::Vec3 ref{len0, 0, 0};
    const f32 angle = vecAngle(ref, v, kZ) * 57.295776f;
    const f32 absAngle = std::fabs(angle);
    f32 a = absAngle;

    if (90.0f < absAngle) a = 180.0f - absAngle;
    a = evalCurve(tw.axeConvertionFromPadAngle, a, 0.0f);
    if (90.0f < absAngle) a = 180.0f - a;
    v = rotateCW(ref, (0.0f <= angle ? 1.0f : -1.0f) * a * -0.017453292f, kZ);

    // Each axis blends toward the input at BlendOnJoyForMove per second (a zero blend snaps)
    const f32 blend = std::fmin(1.0f, tw.blendOnJoyForMove * dt);
    blendX_ = blendX_ == 0.0f ? v.x : (v.x - blendX_) * blend + blendX_;
    blendY_ = blendY_ == 0.0f ? v.y : (v.y - blendY_) * blend + blendY_;
    v.x = blendX_;
    v.y = blendY_;
    blendedStick_ = v;  // the 5th argument 0x100EEBC0 gives back: the look input's move stick
    f32 mag = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    const f32 maxSpeed = puppet.maxSpeed();
    uturn_ = false;
    const f32 fromForward = vecAngle(v, kY, kZ);  // positive when the stick is right of forward

    // Running: a full stick, pushed forward, with the run action held
    run_ = false;
    if (0.8f <= mag && tw.runYmaxValue < blendY_) {
        shotReleaseLatch(true);  // 0x100EF10B: the result is not used
        run_ = in.run;
    }

    // 0x100EEBC0: the U-turn action (V, action 32) just pressed (held and changed), not in deep
    // water (0x10273F60 on the puppet of kind 0, vt+0x94(0)) and unblocked (FUN_100EC380); the
    // run-strafe branch below asks for it too
    const Puppet* kind0 = puppet.puppetOfKind(0);
    const bool deepWater = kind0 && kind0->inDeepWater();
    if (!deepWater && in.uturn && !blocked) uturn_ = true;
    f32 strafe = 0;
    if (!runAllowed || !run_) {
        run_ = false;
        strafe = evalCurve(tw.strafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
    } else {
        f32 minPad = tw.runMinPadInputToConsiderStrafing;
        if (minPad == 0.0f) minPad = 0.1f;
        if (minPad < mag) {
            strafe = evalCurve(tw.runStrafeAngleFromPadAngle, std::fabs(fromForward), 0.0f);
            if (strafe < -0.3f) {
                strafe = 0;
                uturn_ = true;
            }
        }

        mag = 1.0f;
    }

    f32 k = evalCurve(tw.speedCoefFromPad, mag, mag) * maxSpeed;
    const Gear::Vec3 local = rotateCW(kY, (fromForward < 0.0f ? -1.0f : 1.0f) * strafe, kZ) * mag;
    f32 mods = 1.0f;

    for (f32 m : speedModifiers_) mods *= m;
    mods *= k;

    // The body's velocity (vt+0x70) and whether it's on the ground (vt+0xCC)
    Gear::Vec3 vel = puppet.steeringVelocity();
    vel.z = 0;
    const f32 hSpeed = std::sqrt(vel.x * vel.x + vel.y * vel.y);
    const bool inAir = !puppet.onGround();
    Gear::Vec3 dir;

    if (1e-7f < std::fabs(local.x) || 1e-7f < std::fabs(local.y) || 1e-7f < std::fabs(local.z)) {
        const Gear::Vec3 x = puppet.right(), y = puppet.sight();
        const Gear::Vec3 w = x * local.x + y * local.y;
        dir = w * (1.0f / std::sqrt(w.x * w.x + w.y * w.y + w.z * w.z));
    }

    // The time since the body started moving this way, up to 1 s
    if (inAir || std::fabs(hSpeed) <= 1e-7f || Gear::dot(vel, dir) < 0.0f) {
        timerSinceMoved_ = 0;
    } else {
        timerSinceMoved_ += dt;
        if (1.0f - timerSinceMoved_ < 0.0f) timerSinceMoved_ = 1.0f;
    }

    // The angle between the sight (horizontal) and the direction
    Gear::Vec3 sight = puppet.sight();
    sight.z = 0;
    if (std::fabs(sight.x) <= 1e-7f && std::fabs(sight.y) <= 1e-7f) sight = dir;
    const f32 lengths = Gear::dot(sight, sight) * Gear::dot(dir, dir);
    f32 strafeAngle;
    if (-lengths < 0.0f) {
        const f32 c = Gear::dot(sight, dir) / std::sqrt(lengths);
        strafeAngle = c < 1.0f ? (-1.0f < c ? std::acos(c) : 3.1415927f) : 0.0f;
    } else {
        strafeAngle = std::acos(0.0f);
    }

    f32 f = evalCurve(tw.speedFactorFromStrafeAngle, strafeAngle, 1.0f) * mods;
    const f32 depth = puppet.waterDepth();
    if (depth <= 0.0f) {
        if (inAir)
            f *= tw.speedFactorInAir != 0.0f ? tw.speedFactorInAir : 1.0f;
        else
            f *= evalCurve(tw.speedCoefFromTimerSinceMoved, timerSinceMoved_, 1.0f);
    } else {
        f *= evalCurve(tw.speedFactorInWater, depth, 1.0f);
    }

    // The steering's acceleration scale slews at 4/s toward 0.3 in the air
    f32 target = 1.0f;
    if (inAir) {
        target = tw.frictionCoefInAir != 0.0f ? tw.frictionCoefInAir : 1.0f;
    } else if (f < 0.01f) {
        target = tw.frictionCoefStoppingOnGround != 0.0f ? tw.frictionCoefStoppingOnGround : 1.0f;
    }

    const f32 current = puppet.accelScale();
    const f32 diff = target - current;
    if (1e-7f < std::fabs(diff)) {
        f32 step = std::fabs(diff);
        if (dt * 4.0f - step < 0.0f) step = dt * 4.0f;
        puppet.accelScaleSet(step * (diff < 0.0f ? -1.0f : 1.0f) + current);
    }

    moveVelocity_ = dir * f;
}

bool PlayableActor::shotReleaseLatch(bool start) {
    // 0x100DD0E0. The puppet's (vt+0xA8(0)) signal list 6012 (0x177C: authored on 15 animations of
    // 0.77 to 1.67 s, among them the Remington 870's shot, action 40; the weapon switches also wait
    // on it, inventory.md)
    HumanPuppet* p = puppet();
    const bool live = p && p->signalNow(0x177C);
    if (!shotLatchSeen_) {
        shotLatchSeen_ = live;
        if (!live) return false;
    }

    shotLatchNow_ = !live;
    if (!live && !shotLatchReleased_ && start) {
        // The release (0x100D8570 -> 0x10253DA0) into a handle let go at once (0x10024360)
        BehaviourHandle h;
        startResumable(h, 0x21);
        shotLatchReleased_ = true;

        return true;
    }

    return false;
}

f32 PlayableActor::calibrationFactor(MathCurve* curve, const Gear::Vec3& stick) {
    // 0x100E3290 (the move's) and 0x100E33B0 (the look's): 1 unless the stick isn't null (either axis above 1e-7)
    // and the tweak has a curve; then the curve at the stick's direction's angle from X (the unit 2D direction
    // through FUN_10300540 about Z), in degrees, 0 to 360
    if (1e-07f < std::fabs(stick.x) || 1e-07f < std::fabs(stick.y)) {
        const f32 length = std::sqrt(stick.y * stick.y + stick.x * stick.x);
        const f32 inverse = 1.0f / length;
        const Gear::Vec3 direction{inverse * stick.x, inverse * stick.y, inverse * 0.0f};
        const f32 angle = vecAngle(direction, {1, 0, 0}, kZ);
        f32 degrees = angle * 57.295776f;

        if (angle < 0.0f) degrees = degrees + 360.0f;
        if (curve) return g_AIFunctionTable->MTH_FloatCurve(curve, degrees);
    }

    return 1.0f;
}

f32 PlayableActor::aimRotationCoef() const { return weaponInUse_ ? weaponInUse_->aimRotationCoef() : 1.0f; }

}  // namespace Rabbids
