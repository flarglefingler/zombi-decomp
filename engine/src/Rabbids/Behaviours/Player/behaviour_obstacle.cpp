#include "Rabbids/Behaviours/Player/behaviour_obstacle.h"

#include <cmath>

#include "Rabbids/Entity/entity_command.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Gameplay/Traversal/obstacle_low.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {

namespace {
constexpr i64 kSignalWalk = 6005;
constexpr u32 kClimbOverInZde = 0x100001D;
bool nonNull(core::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }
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
    core::Vec3 t = obstacle_->point();
    t.z = t.z - obstacle_->pointHeight();
    core::Vec3 y = obstacle_->direction();
    if (nonNull(y)) {
        const f32 n = 1.0f / std::sqrt(y.y * y.y + y.x * y.x + y.z * y.z);
        y = {y.x * n, y.y * n, y.z * n};
    }

    const core::Vec3 d{y.x * -1.0f, y.y * -1.0f, y.z * -1.0f};
    core::Vec3 x{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(d.z) - 1.0f)) {
        const f32 mx = d.x * -1.0f;
        const f32 n = 1.0f / std::sqrt(d.y * d.y + mx * mx);
        x = {d.y * n, mx * n, n * 0.0f};
    }

    const core::Vec3 z{x.y * d.z - x.z * d.y, x.z * d.x - x.x * d.z, x.x * d.y - x.y * d.x};
    const core::Vec3 s{t.x - d.x * 0.5f, t.y - d.y * 0.5f, t.z - d.z * 0.5f};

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
    core::Vec3 lookT = p ? p->look() : core::Vec3{};
    if (nonNull(d)) {
        const f32 n = 1.0f / std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);
        const core::Vec3 dn{d.x * n, d.y * n, n * d.z};
        if (1e-07f < std::fabs(std::asin(lookT.z) - std::asin(dn.z))) lookT = vecSlerp(lookStart_, dn, ratio, true);
    }

    const core::Vec3 sightT = vecSlerp(sightStart_, d, ratio, true);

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
        const core::Vec3 prev{s.x - d.x, s.y - d.y, s.z - d.z}, next{d.x + s.x, d.y + s.y, d.z + s.z};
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
        const core::Vec3 mv = a.moveVelocity();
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
    core::Mat4 m;
    a.object->matrixGetM44(&m);  // vt+0x3C
    const core::Vec3 look = p->look();
    const f32* r = m.m;
    const core::Vec3 ll{look.y * r[1] + look.x * r[0] + look.z * r[2], look.x * r[4] + look.y * r[5] + look.z * r[6],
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
    const core::Vec3 x{r[4] * sy + r[0] * cy, r[5] * sy + r[1] * cy, r[6] * sy + r[2] * cy};
    const core::Vec3 y{r[4] * cy - r[0] * sy, r[5] * cy - r[1] * sy, r[6] * cy - r[2] * sy};
    const core::Vec3 z{r[8], r[9], r[10]};

    c.sight.direction(y);
    c.sight.exact = true;
    const core::Vec3 w{y.x * ll.y + x.x * ll.x + z.x * ll.z, y.y * ll.y + x.y * ll.x + z.y * ll.z,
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

}  // namespace rabbids
