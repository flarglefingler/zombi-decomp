#include "rabbids/behaviours/player/behaviour_ladder.h"

#include <cmath>

#include "rabbids/entity/entity_command.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/gpe/ladder.h"
#include "rabbids/matrix.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/vector.h"

namespace rabbids {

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

bool nonNull(core::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }
core::Vec3 translation(const core::Mat4& m) { return {m.at(0, 3), m.at(1, 3), m.at(2, 3)}; }

}  // namespace

core::Mat4 zd_BehaviourLadder::snapBox() const {
    // 0x10273E90 (the bone's owner matrix, identity without it) through the puppet's object's
    // matrix (vt+0x3C)
    const HumanPuppet* p = actor_->puppet();
    return p->matrix() * p->boneOrIdentity(kSnapBox1);
}

void zd_BehaviourLadder::place(const core::Mat4& m) {
    // A target block (0x100909D0) with the frame's position, its Y as the sight and the look, its
    // Z as the up, given to the puppet's vt+0xD8 (0x1007A850)
    SteeringTarget cmd;
    cmd.pos = translation(m);
    cmd.dir = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    cmd.up = {m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    cmd.look = cmd.dir;
    actor_->puppet()->place(cmd);
}

void zd_BehaviourLadder::enter(bool) {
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

i32 zd_BehaviourLadder::update(f32 dt, bool abort) {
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

i32 zd_BehaviourLadder::approach(f32 dt) {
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
        if (p.actions().zd_NotPlaying(act) || weaponDown) {
            // The entry: the callback's point brought down by its height (vt+0x60), 0.5 m out
            // along its direction (not normalised); the actor's object within 0.316 m of it
            const core::Vec3 pt = callback_->point(), d = callback_->direction();
            const core::Vec3 tgt{pt.x + d.x * 0.5f, pt.y + d.y * 0.5f, (pt.z - callback_->pointHeight()) + d.z * 0.5f};
            const core::Vec3 o = a.object->zd_PosGet();
            const core::Vec3 e{o.x - tgt.x, o.y - tgt.y, o.z - tgt.z};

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
    core::Vec3 d = callback_->direction();
    if (nonNull(d)) {
        const f32 n = 1.0f / std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);
        d = {d.x * n, d.y * n, d.z * n};
    }

    const core::Vec3 pt = callback_->point();
    const core::Vec3 T{pt.x + d.x * 0.5f, pt.y + d.y * 0.5f, (pt.z - 1.0f) + d.z * 0.5f};
    const core::Vec3 Y{d.x * -1.0f, d.y * -1.0f, d.z * -1.0f};
    core::Vec3 X{1, 0, 0};  // DAT_1035C0D0

    if (1e-07f < std::fabs(std::fabs(Y.z) - 1.0f)) {
        const core::Vec3 c{Y.y, -Y.x, 0.0f};  // Y × (0, 0, 1)
        const f32 n = 1.0f / std::sqrt(c.x * c.x + c.y * c.y);
        X = {c.x * n, c.y * n, 0.0f};
    }

    const core::Vec3 Z{X.y * Y.z - X.z * Y.y, X.z * Y.x - X.x * Y.z, X.x * Y.y - X.y * Y.x};
    f32 t = 0.0f;
    if (!a.lowerPending()) t = a.lowering() ? p.actions().nodeRatio(-1) : 1.0f;  // 0x100E6DC0, 0x100E6D90
    core::Vec3 look = p.look();
    if (nonNull(Y) && 1e-07f < std::fabs(std::asin(look.z) - std::asin(Y.z))) look = vecSlerp(lookStart_, Y, t, true);
    f32 speed = callback_->approachSpeedRatio();  // vt+0x64: m_SpeedAtInteractionPosition
    if (speed < 0.0f) speed = a.maxSpeed() <= 0.0001f ? 0.0f : a.speed() / a.maxSpeed();
    zd_EntityCommand c;
    zd_CommandSpeed arrive;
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

void zd_BehaviourLadder::enterAlign(i32 act) {
    // 0x100FC5C0: the enter pulls SnapBox1 onto the first rung (the bottom's 1, the top's count − 7)
    // over the first half of its action
    HumanPuppet& p = *actor_->puppet();
    core::Mat4 ml;
    ladder_->object->zd_MatrixGetM44(&ml);
    const i32 k = callback_ == &ladder_->up() ? ladder_->barCount() - 7 : 1;
    const f32 h = f32(k) * ladder_->barDistance() + ladder_->barOffset();
    for (int r = 0; r < 3; r++) ml.at(r, 3) = ml.at(r, 3) + ml.at(r, 2) * h;
    const core::Mat4 s = snapBox();
    if (enterFrames_ < 2) {
        snapStart_ = s;  // +0x14: where SnapBox1 starts (the first two frames)
    } else {
        f32 r = 2.0f * p.actions().nodeRatio(-1);  // ACT_NodeRatioGet ×2
        if (1.0f - r < 0.0f) r = 1.0f;

        // The position lerped (0x10042BF0), the rotation slerped through quaternions (0x102FEFB0)
        const core::Vec3 a0 = translation(snapStart_), a1 = translation(ml);
        const f32 tc = r < 0.0f ? 0.0f : r;
        const core::Vec3 pos{a0.x + (a1.x - a0.x) * tc, a0.y + (a1.y - a0.y) * tc, a0.z + (a1.z - a0.z) * tc};
        core::Mat4 mi = matrixSlerp(snapStart_, ml, r);

        mi.at(0, 3) = pos.x;
        mi.at(1, 3) = pos.y;
        mi.at(2, 3) = pos.z;

        // The object placed so that SnapBox1 lands on that frame: (Mp · S⁻¹) · M in the DLL's rows
        // (the inverse is the DLL's 0x1005F560, inverseRows)
        place(mi * inverseRows(s) * p.matrix());
        const i32 next = act == kUpEnter ? 311 : act == kDownEnter ? 313 : -1;
        if (p.actions().zd_NotPlaying(act) && next != -1) {
            p.playAction(next, false, true, 0);
            p.viewModeSet(1, 0.2f);  // vt+0x1C8: the free look
            state_ = 1;
        }
    }

    enterFrames_++;
}

i32 zd_BehaviourLadder::climb() {
    // State 1 (0x100FB5B5)
    PlayableActor& a = *actor_;
    HumanPuppet& p = *a.puppet();
    core::Vec3 look = a.ladderLook();  // +0xC80
    const i32 act = p.actions().action();

    if (p.actions().zd_NotPlaying(act) && isStep(act)) {
        // Snapped to the nearest rung: SnapBox1's distance from the ladder's origin (3D) in rungs,
        // rounded half away from zero
        const core::Mat4 s = snapBox();
        core::Mat4 ml;
        ladder_->object->zd_MatrixGetM44(&ml);
        const f32 dx = ml.at(0, 3) - s.at(0, 3), dy = ml.at(1, 3) - s.at(1, 3), dz = ml.at(2, 3) - s.at(2, 3);
        const f32 dist = std::sqrt((dy * dy + dx * dx) + dz * dz);
        f32 x = (dist - ladder_->barOffset()) * (1.0f / ladder_->barDistance());

        x = 0.0f < x ? x + 0.5f : x - 0.5f;
        const i32 k = i32(x);  // cvttss2si
        const f32 h = f32(k) * ladder_->barDistance() + ladder_->barOffset();
        for (int r = 0; r < 3; r++) ml.at(r, 3) = ml.at(r, 3) + ml.at(r, 2) * h;
        place(ml * inverseRows(s) * p.matrix());
        const core::Vec3 mv = a.ladderMove();  // +0xC74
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
    const core::Mat4 m = p.matrix();
    const core::Vec3 X{m.at(0, 0), m.at(1, 0), m.at(2, 0)}, Y{m.at(0, 1), m.at(1, 1), m.at(2, 1)},
        Z{m.at(0, 2), m.at(1, 2), m.at(2, 2)};
    const f32 cx = std::cos(look.x), sx = std::sin(look.x), cy = std::cos(look.y), sy = std::sin(look.y);
    const core::Vec3 Y1{Y.x * cx - X.x * sx, Y.y * cx - X.y * sx, Y.z * cx - X.z * sx};
    const core::Vec3 Y2{Y1.x * cy + Z.x * sy, Y1.y * cy + Z.y * sy, Y1.z * cy + Z.z * sy};
    SteeringTarget cmd;  // 0x100909D0: its position stays (0, 0, 0)

    cmd.dir = Y;
    cmd.look = Y2;
    p.targetSet(cmd);  // vt+0x110
    return kRunning;
}

i32 zd_BehaviourLadder::leave() {
    // State 2 (0x100FB4DA): the facing held until the exit's action has played
    HumanPuppet& p = *actor_->puppet();
    const i32 act = p.actions().action();
    const bool done = p.actions().zd_NotPlaying(act);  // 0x1025BE80
    const core::Mat4 m = p.matrix();
    SteeringTarget cmd;

    cmd.dir = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    cmd.look = cmd.dir;
    p.targetSet(cmd);
    return done ? kDone : kRunning;
}

void zd_BehaviourLadder::exit(bool aborted) {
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

}  // namespace rabbids
