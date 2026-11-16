#include "Rabbids/Behaviours/Player/PlayerTraversal.h"

#include <cmath>

#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Gameplay/Traversal/obstacle_low.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Gameplay/Doors/DoorBlocker.h"
#include "Rabbids/Gameplay/Interactive/InteractiveCallback.h"

// PlayerTraversal (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerTraversal.cpp               (no class of its own)
//   PlayerTraversal.cpp             (no class of its own)
//   PlayerTraversal.cpp           (no class of its own)
//   PlayerTraversal.cpp              (no class of its own)
namespace Rabbids {

namespace {

constexpr u32 kSnapBox1 = 0x9BD6CFAB;

// The ladder's actions (HumanFPSActionKit: 310 ClimbUp_Enter, 311 / 312 ClimbUp_Left / Right,
// 313 / 314 ClimbDown_Left / Right, 315 / 316 ClimbUp_Left / Right_Exit, 317 / 318 ClimbUp_*_To_Down,
// 319 / 320 ClimbDown_*_To_Up, 321 ClimbDown_Enter, 322 / 323 ClimbDown_*_Exit, 324 / 325
// ClimbUp_WatchOver_Left / Right, 326 _End, 327 _Exit)
constexpr i32 kUpEnter = 310, kDownEnter = 321;

// The next action after a finished one (the jump tables 0x100FC8F0 / 0x100FC904 up,
// 0x100FC910 / 0x100FC924 down, 0x100FC938 / 0x100FC944 the watch-over)
i32 nextUp(i32 a) {
    switch (a) {
        case 310:
            return 311;
        case 311:
            return 312;
        case 312:
            return 311;
        case 313:
            return 319;
        case 314:
            return 320;
        case 317:
        case 318:
            return 320;
        case 319:
        case 320:
            return 312;
        case 321:
            return 320;
        default:
            return 311;  // 315, 316, 322 .. 326, the others
    }
}

i32 nextDown(i32 a) {
    switch (a) {
        case 310:
            return 318;
        case 311:
            return 317;
        case 312:
            return 318;
        case 313:
            return 314;
        case 314:
            return 313;
        case 319:
        case 320:
            return 317;
        case 324:
        case 325:
        case 326:
            return 317;
        default:
            return 313;  // 315 .. 318, 321 .. 323, the others
    }
}

i32 watchOver(i32 a) {
    switch (a) {
        case 310:
        case 311:
        case 319:
        case 320:
        case 326:
            return 324;
        case 312:
            return 325;
        default:
            return -1;
    }
}

bool isStep(i32 a) {
    // the finished actions the snap and the choice run after
    return (311 <= a && a <= 314) || (317 <= a && a <= 320) || (324 <= a && a <= 326);
}

bool nonNull(Gear::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }
Gear::Vec3 translation(const Gear::Mat4& m) { return {m.at(0, 3), m.at(1, 3), m.at(2, 3)}; }

}  // namespace

Gear::Mat4 BehaviourLadder::snapBox() const {
    // 0x10273E90 (the bone's owner matrix, identity without it) through the puppet's object's
    // matrix (vt+0x3C)
    const HumanPuppet* p = actor_->puppet();
    return p->matrix() * p->boneOrIdentity(kSnapBox1);
}

void BehaviourLadder::place(const Gear::Mat4& m) {
    // A target block (0x100909D0) with the frame's position, its Y as the sight and the look, its
    // Z as the up, given to the puppet's vt+0xD8 (0x1007A850)
    SteeringTarget cmd;
    cmd.pos = translation(m);
    cmd.dir = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    cmd.up = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    cmd.look = cmd.dir;
    actor_->puppet()->place(cmd);
}

void BehaviourLadder::enter(bool) {
    // 0x100F6D30. (With the ladder's +0x681, never set, it would start on a rung: dead code.)
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    a.lowerWeapon(1.3f);  // 0x100E5A40
    state_ = 0;
    if (p) p->unColAdd(ladder_->object);  // 0x10272350: DYN_UnColAdd
    a.ladderSet(ladder_);                // 0x100E0750: +0xC8C
    a.weaponFlagsSet(0x200);             // (the RELOAD prompt refreshed as 0x100594B0 does, inline)
    a.landingReactionsSet(false);        // +0xC70
    if (p) lookStart_ = p->look();       // vt+0xFC
    timer_ = 0.0f;
    raiseAtStop_ = true;
    restoreAtStop_ = true;
}

i32 BehaviourLadder::update(f32 dt, bool abort) {
    // 0x100FB490: 3 whenever aborted
    if (!ladder_ || !callback_ || !actor_->puppet()) return abort ? kAborted : kFailed;
    i32 r = kRunning;
    if (state_ == 0)
        r = approach(dt);
    else if (state_ == 1)
        r = climb();
    else if (state_ == 2)
        r = leave();
    if (abort) return kAborted;

    return r;
}

i32 BehaviourLadder::approach(f32 dt) {
    // State 0 (0x100FBDF4)
    PlayableActor& a = *actor_;
    HumanPuppet& p = *a.puppet();
    timer_ = timer_ + dt;
    const bool noReach = !callback_->reachPosition();  // vt+0xA0 (1 in every shipped ladder)
    const i32 act = p.actions().action();              // +0xE8
    if (act != kUpEnter && act != kDownEnter) {
        // 0x100FB490: wait for 49/54 Weapon_TakeIn to finish before starting 310/321.
        // PA vt+0x1D4 is 0x100E6D30, which accepts no lowering action or a finished one.
        const bool weaponDown = a.loweredOrNone();
        if (p.actions().notPlaying(act) || weaponDown) {
            // The entry: the callback's point brought down by its height (vt+0x60), 0.5 m out
            // along its direction (not normalised); the actor's object within 0.316 m of it
            const Gear::Vec3 pt = callback_->point(), d = callback_->direction();
            const Gear::Vec3 tgt{pt.x + d.x * 0.5f, pt.y + d.y * 0.5f, (pt.z - callback_->pointHeight()) + d.z * 0.5f};
            const Gear::Vec3 o = a.object->posGet();
            const Gear::Vec3 e{o.x - tgt.x, o.y - tgt.y, o.z - tgt.z};

            if (e.x * e.x + e.y * e.y + e.z * e.z < 0.1f) {
                const i32 enterAction = callback_ == &ladder_->down() ? kUpEnter
                                        : callback_ == &ladder_->up() ? kDownEnter
                                                                      : -1;

                enterFrames_ = 0;
                p.playAction(enterAction, false, true, 0);  // 0x1025BF60(e, 0, 1)
                a.followModeSet(2);                          // +0x1A4
                p.zdmOff(-1);                                // 0x102723F0(−1): every sphere off
                p.steeringControlSet(2, 0);                  // the steering's +0x1AC |= 2
            }
        }
    }

    if (noReach) return kRunning;
    if (act == kUpEnter || act == kDownEnter) {
        enterAlign(act);
        return kRunning;
    }

    // The walk to the entry: d normalised, the entry 0.5 m out, facing −d; the look slerped from
    // the kept one toward −d by the weapon's lowering
    Gear::Vec3 d = callback_->direction();
    if (nonNull(d)) {
        const f32 n = 1.0f / std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);
        d = {d.x * n, d.y * n, d.z * n};
    }

    const Gear::Vec3 pt = callback_->point();
    const Gear::Vec3 T{pt.x + d.x * 0.5f, pt.y + d.y * 0.5f, (pt.z - 1.0f) + d.z * 0.5f};
    const Gear::Vec3 Y{d.x * -1.0f, d.y * -1.0f, d.z * -1.0f};
    Gear::Vec3 X{1, 0, 0};  // DAT_1035C0D0

    if (1e-07f < std::fabs(std::fabs(Y.z) - 1.0f)) {
        const Gear::Vec3 c{Y.y, -Y.x, 0.0f};  // Y × (0, 0, 1)
        const f32 n = 1.0f / std::sqrt(c.x * c.x + c.y * c.y);
        X = {c.x * n, c.y * n, 0.0f};
    }

    const Gear::Vec3 Z{X.y * Y.z - X.z * Y.y, X.z * Y.x - X.x * Y.z, X.x * Y.y - X.y * Y.x};
    f32 t = 0.0f;
    if (!a.lowerPending()) t = a.lowering() ? p.actions().nodeRatio(-1) : 1.0f;  // 0x100E6DC0, 0x100E6D90
    Gear::Vec3 look = p.look();
    if (nonNull(Y) && 1e-07f < std::fabs(std::asin(look.z) - std::asin(Y.z))) look = vecSlerp(lookStart_, Y, t, true);
    f32 speed = callback_->approachSpeedRatio();  // vt+0x64: m_SpeedAtInteractionPosition
    if (speed < 0.0f) speed = a.maxSpeed() <= 0.0001f ? 0.0f : a.speed() / a.maxSpeed();
    EntityCommand c;
    CommandSpeed arrive;
    arrive.factor2(speed);
    c.goTo(T, 0.0001f, arrive);
    c.speed.factor2(1.0f);
    c.sight.direction(Y);
    c.sight.up = Z;
    c.look.direction(look);
    a.commandSubmit(c);  // 0x1025B880
    if (1.0f < timer_) return kFailed;  // more than 1 s without starting

    return kRunning;
}

void BehaviourLadder::enterAlign(i32 act) {
    // 0x100FC5C0: the enter pulls SnapBox1 onto the first rung (the bottom's 1, the top's count − 7)
    // over the first half of its action
    HumanPuppet& p = *actor_->puppet();
    Gear::Mat4 ml;
    ladder_->object->matrixGetM44(&ml);
    const i32 k = callback_ == &ladder_->up() ? ladder_->barCount() - 7 : 1;
    const f32 h = f32(k) * ladder_->barDistance() + ladder_->barOffset();
    for (int r = 0; r < 3; r++) ml.at(r, 3) = ml.at(r, 3) + ml.at(r, 2) * h;
    const Gear::Mat4 s = snapBox();
    if (enterFrames_ < 2) {
        snapStart_ = s;  // +0x14: where SnapBox1 starts (the first two frames)
    } else {
        f32 r = 2.0f * p.actions().nodeRatio(-1);  // ACT_NodeRatioGet ×2
        if (1.0f - r < 0.0f) r = 1.0f;

        // The position lerped (0x10042BF0), the rotation slerped through quaternions (0x102FEFB0)
        const Gear::Vec3 a0 = translation(snapStart_), a1 = translation(ml);
        const f32 tc = r < 0.0f ? 0.0f : r;
        const Gear::Vec3 pos{a0.x + (a1.x - a0.x) * tc, a0.y + (a1.y - a0.y) * tc, a0.z + (a1.z - a0.z) * tc};
        Gear::Mat4 mi = matrixSlerp(snapStart_, ml, r);

        mi.at(0, 3) = pos.x;
        mi.at(1, 3) = pos.y;
        mi.at(2, 3) = pos.z;

        // The object placed so that SnapBox1 lands on that frame: (Mp · S⁻¹) · M in the DLL's rows
        // (the inverse is the DLL's 0x1005F560, inverseRows)
        place(mi * inverseRows(s) * p.matrix());
        const i32 next = act == kUpEnter ? 311 : act == kDownEnter ? 313 : -1;
        if (p.actions().notPlaying(act) && next != -1) {
            p.playAction(next, false, true, 0);
            p.viewModeSet(1, 0.2f);  // vt+0x1C8: the free look
            state_ = 1;
        }
    }

    enterFrames_++;
}

i32 BehaviourLadder::climb() {
    // State 1 (0x100FB5B5)
    PlayableActor& a = *actor_;
    HumanPuppet& p = *a.puppet();
    Gear::Vec3 look = a.ladderLook();  // +0xC80
    const i32 act = p.actions().action();

    if (p.actions().notPlaying(act) && isStep(act)) {
        // Snapped to the nearest rung: SnapBox1's distance from the ladder's origin (3D) in rungs,
        // rounded half away from zero
        const Gear::Mat4 s = snapBox();
        Gear::Mat4 ml;
        ladder_->object->matrixGetM44(&ml);
        const f32 dx = ml.at(0, 3) - s.at(0, 3), dy = ml.at(1, 3) - s.at(1, 3), dz = ml.at(2, 3) - s.at(2, 3);
        const f32 dist = std::sqrt((dy * dy + dx * dx) + dz * dz);
        f32 x = (dist - ladder_->barOffset()) * (1.0f / ladder_->barDistance());

        x = 0.0f < x ? x + 0.5f : x - 0.5f;
        const i32 k = i32(x);  // cvttss2si
        const f32 h = f32(k) * ladder_->barDistance() + ladder_->barOffset();
        for (int r = 0; r < 3; r++) ml.at(r, 3) = ml.at(r, 3) + ml.at(r, 2) * h;
        place(ml * inverseRows(s) * p.matrix());
        const Gear::Vec3 mv = a.ladderMove();  // +0xC74
        const i32 top = ladder_->barCount() - 7;
        if (1e-07f < std::fabs(mv.y)) {
            i32 n;
            if (0.0f < mv.y) {
                n = nextUp(act);
                if (top <= k) {
                    n = (act == 324 || act == 325) ? 327 : (n == 311 ? 316 : 315);
                    state_ = 2;
                }
            } else {
                n = nextDown(act);
                if (k <= 1) {
                    n = (n == 313 || n == 317) ? 323 : 322;
                    if (restoreAtStop_) p.zdmOn(-1);  // 0x10272520(−1)
                    p.steeringControlSet(0, 2);
                    state_ = 2;
                }
            }

            p.playAction(n, false, true, 0);
        } else if (top <= k) {
            if (0.3f < look.y) {
                const i32 n = watchOver(act);
                if (n != -1) p.playAction(n, false, true, 0);
            } else if (look.y < -0.2f || (look.x * look.x + look.y * look.y + look.z * look.z) < 0.01f) {
                if (act == 324 || act == 325) p.playAction(326, false, true, 0);
            }
        }
    }

    // The free look's target: the body's sight turned by the offsets (yaw about the body's Z,
    // then pitch toward its Z), upward offsets dropped while peeking over
    if ((act == 324 || act == 325) && 0.0f < look.y) look.y = 0.0f;
    if (!nonNull(look)) return kRunning;
    const Gear::Mat4 m = p.matrix();
    const Gear::Vec3 X{m.at(0, 0), m.at(1, 0), m.at(2, 0)}, Y{m.at(0, 1), m.at(1, 1), m.at(2, 1)},
        Z{m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    const f32 cx = std::cos(look.x), sx = std::sin(look.x), cy = std::cos(look.y), sy = std::sin(look.y);
    const Gear::Vec3 Y1{Y.x * cx - X.x * sx, Y.y * cx - X.y * sx, Y.z * cx - X.z * sx};
    const Gear::Vec3 Y2{Y1.x * cy + Z.x * sy, Y1.y * cy + Z.y * sy, Y1.z * cy + Z.z * sy};
    SteeringTarget cmd;  // 0x100909D0: its position stays (0, 0, 0)

    cmd.dir = Y;
    cmd.look = Y2;
    p.targetSet(cmd);  // vt+0x110
    return kRunning;
}

i32 BehaviourLadder::leave() {
    // State 2 (0x100FB4DA): the facing held until the exit's action has played
    HumanPuppet& p = *actor_->puppet();
    const i32 act = p.actions().action();
    const bool done = p.actions().notPlaying(act);  // 0x1025BE80
    const Gear::Mat4 m = p.matrix();
    SteeringTarget cmd;

    cmd.dir = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    cmd.look = cmd.dir;
    p.targetSet(cmd);
    return done ? kDone : kRunning;
}

void BehaviourLadder::exit(bool aborted) {
    // 0x100F8FA0
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    a.followModeSet(0);
    if (raiseAtStop_) a.raiseWeapon(true);  // 0x100E5870(1)
    if (p) {
        p->viewModeSet(0, 0.2f);
        p->steeringControlSet(0, 2);
    }

    callback_->endUse(aborted);  // vt+0xCC
    if (restoreAtStop_ && p) {
        p->zdmOn(-1);
        p->unColRemove(ladder_->object);  // 0x102724B0
    }

    a.ladderSet(nullptr);  // 0x100E0760
    a.weaponFlagsClear(0x200);  // (as 0x100594F0, inline)
    a.landingReactionsSet(false);
}

namespace {
constexpr i64 kSignalWalk = 6005;
constexpr u32 kClimbOverInZde = 0x100001D;
// (nonNull: the ladder's, above, which the three files each had)
}  // namespace

void BehaviourObstacle::enter(bool) {
    // 0x100F6EF0: the weapon lowered (0x100E5A40: 49), the landing reactions off (+0xC70), the
    // sight (vt+0xE8: the puppet object's Y) and the look (vt+0xFC) kept, the soft collision's
    // excluded bits 6 (no soft collision here), the walk-in
    PlayableActor& a = *actor_;
    a.lowerWeapon(1.5f);
    a.landingReactionsSet(false);
    if (HumanPuppet* p = a.puppet()) {
        sightStart_ = p->sight();
        lookStart_ = p->look();
        p->softColGet()->excludedSet(6, 0);  // vt+0xE0 -> 0x100130C0
    }

    moveBlend_ = 0.0f;
    state_ = 0;
}

i32 BehaviourObstacle::update(f32 dt, bool abort) {
    // 0x100FC960: 2 without an obstacle; returns 3 whenever aborted
    if (!obstacle_) return kFailed;
    i32 r = kRunning;
    if (state_ == 0)
        r = walkIn(dt);
    else if (state_ == 1)
        r = vault(dt);
    if (abort) return kAborted;

    return r;
}

i32 BehaviourObstacle::walkIn(f32 dt) {
    (void)dt;
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();

    // The stand point: the obstacle's point brought down to its object (vt+0x70 − vt+0x60), half a
    // metre back along its approach axis; facing it (d = −Y)
    Gear::Vec3 t = obstacle_->point();
    t.z = t.z - obstacle_->pointHeight();
    Gear::Vec3 y = obstacle_->direction();
    if (nonNull(y)) {
        const f32 n = 1.0f / std::sqrt(y.y * y.y + y.x * y.x + y.z * y.z);
        y = {y.x * n, y.y * n, y.z * n};
    }

    const Gear::Vec3 d{y.x * -1.0f, y.y * -1.0f, y.z * -1.0f};
    Gear::Vec3 x{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(d.z) - 1.0f)) {
        const f32 mx = d.x * -1.0f;
        const f32 n = 1.0f / std::sqrt(d.y * d.y + mx * mx);
        x = {d.y * n, mx * n, n * 0.0f};
    }

    const Gear::Vec3 z{x.y * d.z - x.z * d.y, x.z * d.x - x.x * d.z, x.x * d.y - x.y * d.x};
    const Gear::Vec3 s{t.x - d.x * 0.5f, t.y - d.y * 0.5f, t.z - d.z * 0.5f};

    // The turn follows the weapon's lowering: 1.25 × its ratio (0 while it's asked, 1 when none)
    f32 ratio = 0.0f;
    if (!a.lowerPending()) {
        ratio = 1.0f;
        if (a.lowering() && p) {
            const f32 rr = p->actions().nodeRatio(-1) * 1.25f;  // 0x10273260(−1)
            if (0.0f <= 1.0f - rr) ratio = rr;
        }
    }

    // The look slerped from the start's toward d (when their pitches differ), the sight from the
    // start's toward d (FUN_10300CA0, clamped)
    Gear::Vec3 lookT = p ? p->look() : Gear::Vec3{};
    if (nonNull(d)) {
        const f32 n = 1.0f / std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);
        const Gear::Vec3 dn{d.x * n, d.y * n, n * d.z};
        if (1e-07f < std::fabs(std::asin(lookT.z) - std::asin(dn.z))) lookT = vecSlerp(lookStart_, dn, ratio, true);
    }

    const Gear::Vec3 sightT = vecSlerp(sightStart_, d, ratio, true);

    // The command: to the stand point within 1e-4, arriving at the obstacle's speed ratio (1),
    // cruising at the maximum; the sight exact, with the frame's up; the look
    f32 v = obstacle_->approachSpeedRatio();  // vt+0x64
    if (v < 0.0f) v = a.maxSpeed() <= 0.0001f ? 0.0f : a.speed() / a.maxSpeed();
    EntityCommand c;
    CommandSpeed arrive;
    arrive.factor2(v);
    c.goTo(s, 0.0001f, arrive);
    c.speed.factor2(1.0f);
    c.sight.direction(sightT);
    c.sight.up = z;
    c.sight.exact = true;
    c.look.direction(lookT);
    bool arrived;
    if (v == 0.0f) {
        arrived = a.reached(s, z, 0.001f);
    } else {
        const Gear::Vec3 prev{s.x - d.x, s.y - d.y, s.z - d.z}, next{d.x + s.x, d.y + s.y, d.z + s.z};
        arrived = a.reachedOnPath(prev, s, next, z, v * 0.2f);
    }

    // There, with the weapon down (or nearly: 0.9 of its lowering): the vault
    if (arrived && !a.lowerPending() && p &&
        (a.loweredOrNone() || (a.lowering() && 0.9f < p->actions().nodeRatio(-1)))) {
        p->playGenericAction(i32(obstacle_->genericAction()), false, true, 0);  // 0x1025BF90(anim, 0, 1)
        obstacle_->use(a.player());  // vt+0xC8: locked to the player
        for (i32 i = 0; i < obstacle_->unColCount(); i++) p->unColAdd(obstacle_->unColObject(i));
        p->zdmOff(1);  // 0x102723F0: the head sphere off
        a.rumbleClimbObstacle();  // 0x10105E50
        state_ = 1;
    }

    a.commandSubmit(c);  // (the transition's frame too)
    if (u32(obstacle_->genericAction()) == kClimbOverInZde && p) p->steeringNoGravityFrame();  // st +0x23D
    return kRunning;
}

i32 BehaviourObstacle::vault(f32 dt) {
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (!p) return kRunning;

    // The action the generic one maps to (0x100D14C0 without a kept pick: a random pick when it has
    // variations)
    const i32 act = p->genericLookup(obstacle_->genericAction());
    EntityCommand c;

    // In the action's signal list 6005 (its last part) the move input moves the player; the blend
    // +0x28 follows it, read by nothing
    if (p->signalNow(kSignalWalk)) {
        const Gear::Vec3 mv = a.moveVelocity();
        if (nonNull(mv)) {
            c.relativeMove(mv);
            c.speed.value1(std::sqrt((mv.y * mv.y + mv.x * mv.x) + mv.z * mv.z));
            moveBlend_ = dt * 10.0f + moveBlend_;
        } else {
            moveBlend_ = moveBlend_ - dt * 10.0f;
        }

        moveBlend_ = moveBlend_ < 0.0f ? 0.0f : (1.0f - moveBlend_ < 0.0f ? 1.0f : moveBlend_);
    } else {
        moveBlend_ = 0.0f;
    }

    // The yaw input comes back after 20 % of the action (0 until 0.2, 1 at its end); the head
    // sphere back on past 0.76; at once when the wanted action isn't the vault any more
    Gear::Mat4 m;
    a.object->matrixGetM44(&m);  // vt+0x3C
    const Gear::Vec3 look = p->look();
    const f32* r = m.m;
    const Gear::Vec3 ll{look.y * r[1] + look.x * r[0] + look.z * r[2], look.x * r[4] + look.y * r[5] + look.z * r[6],
                        look.x * r[8] + look.y * r[9] + look.z * r[10]};  // FUN_100247F0
    f32 yawScale = 0.0f;

    if (!p->actions().pending(act)) {
        if (p->actions().action() == act) {
            f32 k = p->actions().nodeRatio(-1) - 0.2f;
            yawScale = (0.0f <= k ? k : 0.0f) * 1.25f;
            if (0.7f < yawScale) p->zdmOn(1);
        } else {
            yawScale = 1.0f;
            p->zdmOn(1);
        }
    }

    const f32 yaw = a.yawInput() * yawScale;  // +0x880
    const f32 cy = std::cos(yaw), sy = std::sin(yaw);
    const Gear::Vec3 x{r[4] * sy + r[0] * cy, r[5] * sy + r[1] * cy, r[6] * sy + r[2] * cy};
    const Gear::Vec3 y{r[4] * cy - r[0] * sy, r[5] * cy - r[1] * sy, r[6] * cy - r[2] * sy};
    const Gear::Vec3 z{r[8], r[9], r[10]};

    c.sight.direction(y);
    c.sight.exact = true;
    const Gear::Vec3 w{y.x * ll.y + x.x * ll.x + z.x * ll.z, y.y * ll.y + x.y * ll.x + z.y * ll.z,
                       y.z * ll.y + x.z * ll.x + z.z * ll.z};
    const f32 n = 1.0f / std::sqrt((w.y * w.y + w.x * w.x) + w.z * w.z);

    c.look.direction({w.x * n, w.y * n, w.z * n});
    c.look.exact = true;
    a.commandSubmit(c);
    if (!p->actions().pending(act) && p->actions().notPlaying(act)) return kDone;

    return kRunning;
}

void BehaviourObstacle::exit(bool aborted) {
    // 0x100F9100: the obstacle's use over (vt+0xCC), its collision back, the head sphere on, the
    // weapon raised (with 0x48), the landing reactions still off (the next landing turns them on),
    // the soft collision's bits back
    PlayableActor& a = *actor_;
    obstacle_->endUse(aborted);
    HumanPuppet* p = a.puppet();
    if (p) {
        for (i32 i = 0; i < obstacle_->unColCount(); i++) p->unColRemove(obstacle_->unColObject(i));
        p->zdmOn(1);
    }

    a.raiseWeapon(true);
    a.landingReactionsSet(false);
    if (p) p->softColGet()->excludedSet(0, 6);  // vt+0xE0 -> 0x100130C0
}

namespace {

// The first-person puppet's kit actions (HumanFPSActionKit.ack)
constexpr i32 kLiftTakeOut = 0x78;  // 120 Backpack_Lift_TakeOut (FPS_FGH_W00_Bag_Select_In)
constexpr i32 kLiftWait = 0x79;     // 121 Backpack_Lift_Wait (FPS_WAIT_W00_Bag_Water)
constexpr i32 kLiftMove = 0x7A;     // 122 Backpack_Lift_Move (FPS_MOV_W00_Bag_N_Water_vr01 / 02)
constexpr i32 kLiftTakeIn = 0x7B;   // 123 Backpack_Lift_TakeIn (FPS_FGH_W00_Bag_Select_Out)
constexpr u32 kRightProp1 = 0x9820BF06;  // the bag's bone

// The actor's puppet of kind 0 (+0xBC vt+0x94(0); the actor's vt+0xA8(0), 0x100DF640)
Puppet* mainPuppet(PlayableActor& a) { return a.puppet() ? a.puppet()->puppetOfKind(0) : nullptr; }

// 0x1025BF60: the actor's puppet's vt+0x128 (PlayAction) with the flags
void play(PlayableActor& a, i32 action, bool b1, bool b2) {
    if (a.puppet()) a.puppet()->playAction(action, b1, b2, 0);
}

// The actor's 0x1025BE80 (its puppet's action not playing, 0x10273350; true without a puppet) and
// 0x1025BEC0 (its PlayAction pending, 0x10273500; false without)
bool notPlaying(PlayableActor& a, i32 action) { return !a.puppet() || a.puppet()->actions().notPlaying(action); }
bool pending(PlayableActor& a, i32 action) { return a.puppet() && a.puppet()->actions().pending(action); }

// A reference that still holds its object (+8 > 0, +4)
OBJ* resolve(OBJRef* ref) { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

}  // namespace

void BehaviourDeepWater::enter(bool) {
    // 0x100F8AF0
    PlayableActor& a = *actor_;
    puppet_ = mainPuppet(a);  // vt+0xA8(0)
    if (puppet_) puppet_->deepWaterSet(true);  // 0x102722B0
    a.lowerWeapon(1.5f);  // 0x100E5A40(1.5)
    bag_ = nullptr;
    bagLink_ = -1;
    state_ = 0;
}

i32 BehaviourDeepWater::update(f32, bool abort) {
    // 0x10105900
    PlayableActor& a = *actor_;
    i32 result = kRunning;
    switch (state_) {
        case 0:
            // The weapon away (0x100E6D30): the bag taken out (the lift's take-out), and the backpack
            // object (the puppet's vt+0x1B8, 0x10072380: m_BackpackTemplate's copy) rendered and
            // linked to RightProp1 (0x10272150, no offset), kept (+0xC) unless it already is
            if (a.loweredOrNone()) {
                play(a, kLiftTakeOut, true, false);
                state_ = 1;
                if (!resolve(bag_))
                    if (auto* human = dynamic_cast<HumanPuppet*>(puppet_))
                        if (OBJ* b = human->backpackObject()) {
                            g_AIFunctionTable->OBJ_ControlRenderSet(b, 1);
                            bagLink_ = puppet_->boneLink(b, kRightProp1, nullptr);
                            bag_ = g_AIFunctionTable->OBJ_ObjRefGet(b);
                        }
            }

            break;
        case 1:
            // The take-out played (the puppet of kind 0's 0x10273500 / 0x10273350)
            if (Puppet* p = mainPuppet(a);
                p && !p->actions().pending(kLiftTakeOut) && p->actions().notPlaying(kLiftTakeOut))
                state_ = 2;

            break;
        case 2: {
            // No deeper than 1.08 m (0x10273F90 on the puppet of kind 0): the bag put back (the
            // take-in); else held, still (Wait) or, faster than 0.05 m/s on the ground (the actor's
            // vt+0x6C, vt+0xCC), walking (Move), asked again when another action plays or the one
            // it plays has ended
            Puppet* p = mainPuppet(a);
            if (!(p && p->waterDepthOver(1.08f))) {
                play(a, kLiftTakeIn, true, false);
                state_ = 3;
                break;
            }

            const bool onGround = a.puppet() && a.puppet()->onGround();  // vt+0xCC (0x100542A0)
            const i32 want = (0.05f < a.speed() && onGround) ? kLiftMove : kLiftWait;
            const i32 cur = a.puppet() ? a.puppet()->actions().action() : -1;  // +0xBC +0xE8

            if (cur != want || (notPlaying(a, cur) && !pending(a, cur) && notPlaying(a, want)))
                play(a, want, true, false);
            break;
        }
        case 3:
            if (Puppet* p = mainPuppet(a);
                p && !p->actions().pending(kLiftTakeIn) && p->actions().notPlaying(kLiftTakeIn))
                result = kDone;
            break;
        default:
            break;
    }

    if (abort) result = kAborted;
    return result;
}

void BehaviourDeepWater::exit(bool) {
    // 0x100FA660
    PlayableActor& a = *actor_;
    if (puppet_) {
        if (OBJ* b = resolve(bag_)) {
            g_AIFunctionTable->OBJ_ControlRenderSet(b, 0);
            if (bagLink_ != -1) puppet_->boneUnlink(bagLink_);  // 0x102722D0
            bag_ = nullptr;
        }

        puppet_->deepWaterSet(false);  // 0x102722C0
    }

    a.raiseWeapon(true);  // 0x100E5870(1)
}

namespace {

// (kSnapBox1: the ladder's, above)

// The pull's actions (HumanFPSActionKit: 360 Interaction_Pull_Right_Begin, 361 _Loop (custom flags
// 0xF000: the magic box moves the body, 2 m to its left over 1.167 s), 362 _End; 363..365 the
// same _Left_ ones, to its right)
constexpr i32 kRightBegin = 0x168, kRightLoop = 0x169, kRightEnd = 0x16A;
constexpr i32 kLeftBegin = 0x16B, kLeftLoop = 0x16C, kLeftEnd = 0x16D;

// (nonNull: the ladder's, above, which the three files each had)

f32 moveToward0(f32 to, f32 maxStep) {
    // FUN_100113D0(0, to, maxStep)
    if (maxStep < std::fabs(to - 0.0f)) return 0.0f <= to - 0.0f ? maxStep * 1.0f + 0.0f : maxStep * -1.0f + 0.0f;
    return to;
}

// The lock's door's AI (0x100A6800 on the lock's +0x3D8, 0x100F6650)
Door* doorOf(const DoorBlocker* lock) {
    OBJ* o = lock->doorObject();
    return o ? instanceOf<Door>(o) : nullptr;
}

}  // namespace

OBJ* BehaviourCommode::commode() const {
    // 0x100F6570
    return lock_ && lock_->type() == 5 ? lock_->blocker() : nullptr;
}

bool BehaviourCommode::right() const {
    // (0x10101A60's choices: in place, side 1 the left ones; aside, side 1 the right ones)
    return lock_->on() ? lock_->commodeSide() != 1 : lock_->commodeSide() == 1;
}

void BehaviourCommode::enter(bool) {
    // 0x100F7E80: the weapon lowered (0x100E5A40 at 1.0), the commode's sound kit (OBJ_MDFGet class
    // 0x16), the soft collision's excluded bits 6 (puppet vt+0xE0(6, 0) -> 0x100130C0)
    PlayableActor& a = *actor_;
    state_ = 0;
    a.lowerWeapon(1.0f);
    kit_ = nullptr;
    loopSound_ = 0;
    if (OBJ* c = commode()) kit_ = g_AIFunctionTable->OBJ_MDFGet(c, 0x16, 0);
    if (HumanPuppet* p = a.puppet()) p->softColGet()->excludedSet(6, 0);
}

i32 BehaviourCommode::update(f32 dt, bool abort) {
    // 0x10101A60: 3 whenever aborted. [I] Without its lock, callback or commode (the DLL
    // dereferences them): failed
    if (!lock_ || !callback_ || !commode() || !actor_->puppet()) return abort ? kAborted : kFailed;
    i32 r = kRunning;
    if (state_ == 0)
        r = approach(dt);
    else if (state_ == 1)
        r = pull();
    else if (state_ == 2)
        r = leave();
    if (abort) return kAborted;

    return r;
}

i32 BehaviourCommode::approach(f32 dt) {
    // State 0 (0x10101D76)
    PlayableActor& a = *actor_;
    HumanPuppet& p = *a.puppet();
    OBJ* c = commode();
    const bool noReach = !callback_->reachPosition();  // vt+0xA0 (1 on every commode)
    const i32 act = p.actions().action();               // the puppet's +0xE8
    const f32 off = lock_->commodeSynchroOffset();      // +0x64

    // The door's zombie damage cleared (D+0x644, D+0x640), every frame of the push
    Door* door = doorOf(lock_);
    if (door) door->damageClear();
    if (act != kRightBegin && act != kLeftBegin) {
        // Arrived (the actor's object within 0.316 m of the stand point: the callback's point 0.4 m
        // past the synchro offset back from the commode's sight, at the door's height) with the
        // last action over (the weapon's lowering): the begin and the Move_Start sound (item 1)
        if (p.actions().notPlaying(act)) {  // 0x1025BE80
            const Gear::Vec3 pt = callback_->point();               // vt+0x70
            const f32 z = callback_->object->posGet().z;         // the template's object: the door
            const Gear::Vec3 s = c->sightGet();
            const f32 k = off + 0.4f;
            const Gear::Vec3 t{pt.x - s.x * k, pt.y - s.y * k, z - s.z * k};
            const Gear::Vec3 o = a.object->posGet();
            const f32 dx = o.x - t.x, dy = o.y - t.y, dz = o.z - t.z;

            if ((dy * dy + dx * dx) + dz * dz < 0.1f) {
                beginFrames_ = 0;
                p.playAction(right() ? kRightBegin : kLeftBegin, false, true, 0);  // 0x1025BF60(b, 0, 1)
                if (kit_) g_AIFunctionTable->SND_Play(kit_, 1, c, 0);
            }
        }
    }

    if (noReach) return kRunning;
    if (act == kRightBegin || act == kLeftBegin) {
        begin();
        return kRunning;
    }

    // The walk to the stand point: the callback's point brought down by its height (vt+0x60), the
    // synchro offset and 0.4 m back from the commode's sight, facing that sight with the frame's up
    const f32 k = off + 0.4f;
    const Gear::Vec3 s = c->sightGet();
    Gear::Vec3 pt = callback_->point();

    pt.z = pt.z - callback_->pointHeight();
    const Gear::Vec3 t{pt.x - k * s.x, pt.y - k * s.y, pt.z - k * s.z};
    Gear::Vec3 x{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(s.z) - 1.0f)) {
        const f32 mx = s.x * -1.0f;
        const f32 n = 1.0f / std::sqrt(mx * mx + s.y * s.y);
        x = {n * s.y, n * mx, n * 0.0f};
    }

    const Gear::Vec3 up{x.y * s.z - x.z * s.y, x.z * s.x - x.x * s.z, x.x * s.y - x.y * s.x};

    // The view pitches toward 0.2 m above the callback's point (from the eye) at most π rad/s, about
    // the actor's X
    const Gear::Vec3 tp = callback_->point();
    const Gear::Vec3 eye = a.eye();  // vt+0x5C
    Gear::Vec3 v{tp.x - eye.x, tp.y - eye.y, (tp.z + 0.2f) - eye.z};
    Gear::Vec3 cur = p.look();  // 0x10024220: the puppet's vt+0xFC

    if (nonNull(v)) {
        const f32 vz = v.z / std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z);
        const f32 diff = std::asin(cur.z) - std::asin(vz);
        if (1e-07f < std::fabs(diff)) {
            const Gear::Vec3 ax = a.object->xAxisGet();     // the actor object's vt+0x24
            cur = rotateCW(cur, moveToward0(diff, dt * 3.1415927f), ax);  // FUN_103016D0
        }
    }

    // The command: to the point within 1e-4, arriving at m_SpeedAtInteractionPosition's share of the
    // maximum (0 on every commode; below 0 the current speed's), cruising at the maximum
    f32 ratio = callback_->approachSpeedRatio();  // vt+0x64
    if (ratio < 0.0f) ratio = a.maxSpeed() <= 0.0001f ? 0.0f : a.speed() / a.maxSpeed();
    EntityCommand cmd;
    CommandSpeed arrive;
    arrive.factor2(ratio);
    cmd.goTo(t, 0.0001f, arrive);  // 0x1025A420
    cmd.speed.factor2(1.0f);
    cmd.sight.direction(s);
    cmd.sight.up = up;  // 0x1025A4A0
    cmd.look.direction(cur);
    a.commandSubmit(cmd);  // 0x1025B880

    return kRunning;
}

void BehaviourCommode::begin() {
    // State 0 while the begin plays (0x10102419): SnapBox1's world matrix kept the first two frames
    // (+0x14, not read again); from the third, the body placed every frame so that SnapBox1 lands
    // on the commode's matrix, less the synchro offset along its sight (a command to there and the
    // puppet's placement, vt+0xD8). Once the begin has played: the loop, the door closed fast when
    // the commode is to go in front of an open one, the Move_Lp sound (item 2), the follow hooked
    // on the puppet's update, the commode out of the puppet's collision, state 1.
    PlayableActor& a = *actor_;
    HumanPuppet& p = *a.puppet();
    OBJ* c = commode();
    const Gear::Mat4 mp = p.matrix();  // vt+0x3C
    Gear::Mat4 ms;

    c->matrixGetM44(&ms);
    const Gear::Mat4 sw = mp * p.boneOrIdentity(kSnapBox1);  // 0x10273E90, then 0x10012790(B, Mp)
    if (beginFrames_ < 2) {
        snapStart_ = sw;  // 0x10044650
    } else {
        // Mp · Sw⁻¹ · Ms in the DLL's rows (0x1005F560, 0x10012790 twice); the inverse is the
        // DLL's, inverseRows
        const Gear::Mat4 mn = ms * inverseRows(sw) * mp;
        const f32 off = lock_->commodeSynchroOffset();
        const Gear::Vec3 s = c->sightGet();
        const Gear::Vec3 pos{mn.at(0, 3) - s.x * off, mn.at(1, 3) - s.y * off, mn.at(2, 3) - s.z * off};
        const Gear::Vec3 y{mn.at(0, 1), mn.at(1, 1), mn.at(2, 1)}, z{mn.at(0, 2), mn.at(1, 2), mn.at(2, 2)};
        EntityCommand cmd;

        cmd.goToValue(pos, 0.0001f, 0.0f);  // 0x1025A460
        cmd.sight.direction(y);
        cmd.sight.up = z;
        cmd.look.direction(y);
        a.commandSubmit(cmd);

        // The placement's block (0x100909D0): the command's target (0x10259B90), sight, up and look
        SteeringTarget t;
        t.pos = cmd.targetPos;
        t.dir = y;
        t.up = z;
        t.look = y;
        if (p.actions().notPlaying(p.actions().action())) {  // 0x10273350 on +0xE8
            p.playAction(right() ? kRightLoop : kLeftLoop, false, true, 0);
            if (!lock_->on()) {
                // 0x100A7580, 0x10155FE0(the actor's +0x328, 1)
                Door* door = doorOf(lock_);
                if (door && door->openOrHidden()) door->closeFast(true);
            }

            if (kit_) loopSound_ = g_AIFunctionTable->SND_Play(kit_, 2, c, 0);
            p.updateDelegateSet(this, &followThunk);  // 0x10090BA0(this, 0x10106CB0)
            p.unColAdd(c);                            // 0x10272350
            t.f51 = true;                             // placed, not moved
            state_ = 1;
        }

        p.place(t);  // vt+0xD8
    }

    beginFrames_++;
}

void BehaviourCommode::follow() {
    // 0x10106CB0 (the puppet's update delegate, first in its update: after its DYN's apply, before
    // its action kit's): while the loop plays, the commode's position SnapBox1's (its owner matrix
    // through the puppet's object's) moved by the synchro offset along the puppet's Y, the
    // commode's own height kept; its sight stays. The original reuses the point's world z for its
    // local z when it computes x and y (a register reused): reproduced (docs/known-bugs.md #39;
    // nothing with the body upright).
    HumanPuppet& p = *actor_->puppet();
    const i32 act = p.actions().action();
    if (act != kRightLoop && act != kLeftLoop) return;
    OBJ* c = commode();
    if (!c) return;
    const Gear::Mat4 pm = p.matrix();  // vt+0x3C
    const f32* P = pm.m;
    const Gear::Mat4 bone = p.boneOrIdentity(kSnapBox1);
    const f32* B = bone.m;
    const f32 z = ((P[6] * B[13] + P[2] * B[12]) + P[10] * B[14]) + P[14];
    const f32 y13 = B[13] + lock_->commodeSynchroOffset();
    const f32 x = ((P[4] * y13 + P[0] * B[12]) + P[8] * z) + P[12];
    const f32 y = ((P[5] * y13 + P[1] * B[12]) + P[9] * z) + P[13];
    const Gear::Vec3 to{x, y, c->posGet().z};

    c->posSet(&to);  // vt+0x1C
}

i32 BehaviourCommode::pull() {
    // State 1 (0x10101AFC): the destination, aside (+0x424) for a commode in place, else the door's
    // interaction point (0x100F65B0), less the commode's sight (a unit vector taken from a point:
    // docs/known-bugs.md #40); done when the actor's object passed it across its own X the way the
    // loop goes (the right loop, 361, moves to its left)
    PlayableActor& a = *actor_;
    HumanPuppet& p = *a.puppet();
    Door* door = doorOf(lock_);

    if (!door) {
        state_ = 2;
        return kRunning;
    }

    door->damageClear();
    const Gear::Vec3 dest = lock_->on() ? lock_->offPosition() : door->callback().point();
    const f32 tz = callback_->object->posGet().z;
    const Gear::Vec3 s = commode()->sightGet();
    const Gear::Vec3 v{dest.x - s.x, dest.y - s.y, tz - s.z};
    const Gear::Vec3 x = a.object->xAxisGet();
    const Gear::Vec3 o = a.object->posGet();
    const f32 d = ((v.y - o.y) * x.y + (v.x - o.x) * x.x) + (v.z - o.z) * x.z;
    const i32 act = p.actions().action();

    if ((d < 0.0f && act == kLeftLoop) || (0.0f < d && act == kRightLoop)) {
        p.playAction(right() ? kRightEnd : kLeftEnd, false, true, 0);
        if (loopSound_) {
            g_AIFunctionTable->SND_InstanceStop(loopSound_);
            loopSound_ = 0;
        }

        state_ = 2;
        return kRunning;
    }

    // A loop that played out starts again
    if (p.actions().notPlaying(act)) p.playAction(right() ? kRightLoop : kLeftLoop, false, true, 0);
    return kRunning;
}

i32 BehaviourCommode::leave() {
    // State 2 (0x10101A8B): done once neither end is asked for nor playing; the lock used and
    // succeeded (+0x3E1, +0x3D5), which switches it once the use is over (0x1016C0C0)
    const PuppetActions& acts = actor_->puppet()->actions();
    if (acts.pending(kRightEnd) || !acts.notPlaying(kRightEnd)) return kRunning;  // 0x1025BEC0, 0x1025BE80
    if (acts.pending(kLeftEnd) || !acts.notPlaying(kLeftEnd)) return kRunning;
    lock_->pushDone();

    return kDone;
}

void BehaviourCommode::exit(bool aborted) {
    // 0x100F9E30: an aborted push's loop sound stopped; the follow unhooked (+0x220 = +0x228 = 0);
    // the commode in the puppet's collision again (0x102724B0); the weapon raised (0x100E5870(1));
    // the use over (vt+0xCC); the soft collision's bits back (vt+0xE0(0, 6))
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (aborted && loopSound_) {
        g_AIFunctionTable->SND_InstanceStop(loopSound_);
        loopSound_ = 0;
    }

    if (p) {
        p->updateDelegateSet(nullptr, nullptr);
        if (lock_) p->unColRemove(commode());
    }

    a.raiseWeapon(true);
    if (callback_) callback_->endUse(aborted);
    if (p) p->softColGet()->excludedSet(0, 6);
}

}  // namespace Rabbids
