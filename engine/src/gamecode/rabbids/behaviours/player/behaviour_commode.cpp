#include "rabbids/behaviours/player/behaviour_commode.h"

#include <cmath>

#include "rabbids/class_registration.h"
#include "rabbids/gpe/door.h"
#include "rabbids/gpe/door_blocker.h"
#include "rabbids/entity/entity_command.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/gpe/interactive_callback.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {

constexpr u32 kSnapBox1 = 0x9BD6CFAB;
// The pull's actions (HumanFPSActionKit: 360 Interaction_Pull_Right_Begin, 361 _Loop (custom flags
// 0xF000: the magic box moves the body, 2 m to its left over 1.167 s), 362 _End; 363..365 the
// same _Left_ ones, to its right)
constexpr i32 kRightBegin = 0x168, kRightLoop = 0x169, kRightEnd = 0x16A;
constexpr i32 kLeftBegin = 0x16B, kLeftLoop = 0x16C, kLeftEnd = 0x16D;

bool nonNull(core::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }

f32 moveToward0(f32 to, f32 maxStep) {
    // FUN_100113D0(0, to, maxStep)
    if (maxStep < std::fabs(to - 0.0f)) return 0.0f <= to - 0.0f ? maxStep * 1.0f + 0.0f : maxStep * -1.0f + 0.0f;
    return to;
}

// The lock's door's AI (0x100A6800 on the lock's +0x3D8, 0x100F6650)
Door* doorOf(const DoorBlocker* lock) {
    zd_OBJ* o = lock->doorObject();
    return o ? instanceOf<Door>(o) : nullptr;
}

}  // namespace

zd_OBJ* zd_BehaviourCommode::commode() const {
    // 0x100F6570
    return lock_ && lock_->type() == 5 ? lock_->blocker() : nullptr;
}

bool zd_BehaviourCommode::right() const {
    // (0x10101A60's choices: in place, side 1 the left ones; aside, side 1 the right ones)
    return lock_->on() ? lock_->commodeSide() != 1 : lock_->commodeSide() == 1;
}

void zd_BehaviourCommode::enter(bool) {
    // 0x100F7E80: the weapon lowered (0x100E5A40 at 1.0), the commode's sound kit (OBJ_MDFGet class
    // 0x16), the soft collision's excluded bits 6 (puppet vt+0xE0(6, 0) -> 0x100130C0)
    PlayableActor& a = *actor_;
    state_ = 0;
    a.lowerWeapon(1.0f);
    kit_ = nullptr;
    loopSound_ = 0;
    if (zd_OBJ* c = commode()) kit_ = g_AIFunctionTable->OBJ_MDFGet(c, 0x16, 0);
    if (HumanPuppetFPS* p = a.puppet()) p->softCol().excludedSet(6, 0);
}

i32 zd_BehaviourCommode::update(f32 dt, bool abort) {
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

i32 zd_BehaviourCommode::approach(f32 dt) {
    // State 0 (0x10101D76)
    PlayableActor& a = *actor_;
    HumanPuppetFPS& p = *a.puppet();
    zd_OBJ* c = commode();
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
        if (p.actions().zd_NotPlaying(act)) {  // 0x1025BE80
            const core::Vec3 pt = callback_->point();               // vt+0x70
            const f32 z = callback_->object->zd_PosGet().z;         // the template's object: the door
            const core::Vec3 s = c->zd_SightGet();
            const f32 k = off + 0.4f;
            const core::Vec3 t{pt.x - s.x * k, pt.y - s.y * k, z - s.z * k};
            const core::Vec3 o = a.object->zd_PosGet();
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
    const core::Vec3 s = c->zd_SightGet();
    core::Vec3 pt = callback_->point();
    pt.z = pt.z - callback_->pointHeight();
    const core::Vec3 t{pt.x - k * s.x, pt.y - k * s.y, pt.z - k * s.z};
    core::Vec3 x{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(s.z) - 1.0f)) {
        const f32 mx = s.x * -1.0f;
        const f32 n = 1.0f / std::sqrt(mx * mx + s.y * s.y);
        x = {n * s.y, n * mx, n * 0.0f};
    }
    const core::Vec3 up{x.y * s.z - x.z * s.y, x.z * s.x - x.x * s.z, x.x * s.y - x.y * s.x};
    // The view pitches toward 0.2 m above the callback's point (from the eye) at most π rad/s, about
    // the actor's X
    const core::Vec3 tp = callback_->point();
    const core::Vec3 eye = a.eye();  // vt+0x5C
    core::Vec3 v{tp.x - eye.x, tp.y - eye.y, (tp.z + 0.2f) - eye.z};
    core::Vec3 cur = p.look();  // 0x10024220: the puppet's vt+0xFC
    if (nonNull(v)) {
        const f32 vz = v.z / std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z);
        const f32 diff = std::asin(cur.z) - std::asin(vz);
        if (1e-07f < std::fabs(diff)) {
            const core::Vec3 ax = a.object->zd_XAxisGet();     // the actor object's vt+0x24
            cur = rotateCW(cur, moveToward0(diff, dt * 3.1415927f), ax);  // FUN_103016D0
        }
    }
    // The command: to the point within 1e-4, arriving at m_SpeedAtInteractionPosition's share of the
    // maximum (0 on every commode; below 0 the current speed's), cruising at the maximum
    f32 ratio = callback_->approachSpeedRatio();  // vt+0x64
    if (ratio < 0.0f) ratio = a.maxSpeed() <= 0.0001f ? 0.0f : a.speed() / a.maxSpeed();
    zd_EntityCommand cmd;
    zd_CommandSpeed arrive;
    arrive.factor2(ratio);
    cmd.goTo(t, 0.0001f, arrive);  // 0x1025A420
    cmd.speed.factor2(1.0f);
    cmd.sight.direction(s);
    cmd.sight.up = up;  // 0x1025A4A0
    cmd.look.direction(cur);
    a.commandSubmit(cmd);  // 0x1025B880
    return kRunning;
}

void zd_BehaviourCommode::begin() {
    // State 0 while the begin plays (0x10102419): SnapBox1's world matrix kept the first two frames
    // (+0x14, not read again); from the third, the body placed every frame so that SnapBox1 lands
    // on the commode's matrix, less the synchro offset along its sight (a command to there and the
    // puppet's placement, vt+0xD8). Once the begin has played: the loop, the door closed fast when
    // the commode is to go in front of an open one, the Move_Lp sound (item 2), the follow hooked
    // on the puppet's update, the commode out of the puppet's collision, state 1.
    PlayableActor& a = *actor_;
    HumanPuppetFPS& p = *a.puppet();
    zd_OBJ* c = commode();
    const core::Mat4 mp = p.matrix();  // vt+0x3C
    core::Mat4 ms;
    c->zd_MatrixGetM44(&ms);
    const core::Mat4 sw = mp * p.boneOrIdentity(kSnapBox1);  // 0x10273E90, then 0x10012790(B, Mp)
    if (beginFrames_ < 2) {
        snapStart_ = sw;  // 0x10044650
    } else {
        // Mp · Sw⁻¹ · Ms in the DLL's rows (0x1005F560, 0x10012790 twice). [I] The inverse is
        // core::Mat4's general one, the DLL's 0x1005F560 another (as the ladder's)
        const core::Mat4 mn = ms * sw.inverse() * mp;
        const f32 off = lock_->commodeSynchroOffset();
        const core::Vec3 s = c->zd_SightGet();
        const core::Vec3 pos{mn.at(0, 3) - s.x * off, mn.at(1, 3) - s.y * off, mn.at(2, 3) - s.z * off};
        const core::Vec3 y{mn.at(0, 1), mn.at(1, 1), mn.at(2, 1)}, z{mn.at(0, 2), mn.at(1, 2), mn.at(2, 2)};
        zd_EntityCommand cmd;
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
        if (p.actions().zd_NotPlaying(p.actions().action())) {  // 0x10273350 on +0xE8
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

void zd_BehaviourCommode::follow() {
    // 0x10106CB0 (the puppet's update delegate, first in its update: after its DYN's apply, before
    // its action kit's): while the loop plays, the commode's position SnapBox1's (its owner matrix
    // through the puppet's object's) moved by the synchro offset along the puppet's Y, the
    // commode's own height kept; its sight stays. The original reuses the point's world z for its
    // local z when it computes x and y (a register reused): reproduced (docs/known-bugs.md #39;
    // nothing with the body upright).
    HumanPuppetFPS& p = *actor_->puppet();
    const i32 act = p.actions().action();
    if (act != kRightLoop && act != kLeftLoop) return;
    zd_OBJ* c = commode();
    if (!c) return;
    const core::Mat4 pm = p.matrix();  // vt+0x3C
    const f32* P = pm.m;
    const core::Mat4 bone = p.boneOrIdentity(kSnapBox1);
    const f32* B = bone.m;
    const f32 z = ((P[6] * B[13] + P[2] * B[12]) + P[10] * B[14]) + P[14];
    const f32 y13 = B[13] + lock_->commodeSynchroOffset();
    const f32 x = ((P[4] * y13 + P[0] * B[12]) + P[8] * z) + P[12];
    const f32 y = ((P[5] * y13 + P[1] * B[12]) + P[9] * z) + P[13];
    const core::Vec3 to{x, y, c->zd_PosGet().z};
    c->zd_PosSet(&to);  // vt+0x1C
}

i32 zd_BehaviourCommode::pull() {
    // State 1 (0x10101AFC): the destination, aside (+0x424) for a commode in place, else the door's
    // interaction point (0x100F65B0), less the commode's sight (a unit vector taken from a point:
    // docs/known-bugs.md #40); done when the actor's object passed it across its own X the way the
    // loop goes (the right loop, 361, moves to its left)
    PlayableActor& a = *actor_;
    HumanPuppetFPS& p = *a.puppet();
    Door* door = doorOf(lock_);
    if (!door) {
        state_ = 2;
        return kRunning;
    }
    door->damageClear();
    const core::Vec3 dest = lock_->on() ? lock_->offPosition() : door->callback().point();
    const f32 tz = callback_->object->zd_PosGet().z;
    const core::Vec3 s = commode()->zd_SightGet();
    const core::Vec3 v{dest.x - s.x, dest.y - s.y, tz - s.z};
    const core::Vec3 x = a.object->zd_XAxisGet();
    const core::Vec3 o = a.object->zd_PosGet();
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
    if (p.actions().zd_NotPlaying(act)) p.playAction(right() ? kRightLoop : kLeftLoop, false, true, 0);
    return kRunning;
}

i32 zd_BehaviourCommode::leave() {
    // State 2 (0x10101A8B): done once neither end is asked for nor playing; the lock used and
    // succeeded (+0x3E1, +0x3D5), which switches it once the use is over (0x1016C0C0)
    const PuppetActions& acts = actor_->puppet()->actions();
    if (acts.pending(kRightEnd) || !acts.zd_NotPlaying(kRightEnd)) return kRunning;  // 0x1025BEC0, 0x1025BE80
    if (acts.pending(kLeftEnd) || !acts.zd_NotPlaying(kLeftEnd)) return kRunning;
    lock_->pushDone();
    return kDone;
}

void zd_BehaviourCommode::exit(bool aborted) {
    // 0x100F9E30: an aborted push's loop sound stopped; the follow unhooked (+0x220 = +0x228 = 0);
    // the commode in the puppet's collision again (0x102724B0); the weapon raised (0x100E5870(1));
    // the use over (vt+0xCC); the soft collision's bits back (vt+0xE0(0, 6))
    PlayableActor& a = *actor_;
    HumanPuppetFPS* p = a.puppet();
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
    if (p) p->softCol().excludedSet(0, 6);
}

}  // namespace rabbids
