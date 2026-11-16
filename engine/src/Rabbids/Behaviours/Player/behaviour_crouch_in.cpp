#include "Rabbids/Behaviours/Player/behaviour_crouch_in.h"

#include <cmath>

#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Entity/entity_command.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Math/vector.h"

namespace rabbids {

namespace {
constexpr i32 kCrouched = 0x46;
f32 moveToward0(f32 to, f32 maxStep) {
    // FUN_100113D0(0, to, maxStep)
    if (maxStep < std::fabs(to - 0.0f)) return 0.0f <= to - 0.0f ? maxStep * 1.0f + 0.0f : maxStep * -1.0f + 0.0f;
    return to;
}
}  // namespace

void BehaviourCrouchIn::enter(bool) {
    // 0x100F70D0
    PlayableActor& a = *actor_;
    area_ = a.crouchArea();  // +0xC90
    HumanPuppet* p = a.puppet();
    if (p) p->requestCrouch();  // vt+0x168
    a.lowerWeapon(1.5f);        // 0x100E5A40: 52 Weapon_StandToCrouch

    // PC_Fol_Crouch (74, the effects) and ONO_EFF_CROUCH (14, the voice), into local lists
    SoundInstanceList foley{{0}, 0}, voice{{0}, 0};
    a.playSound(74, foley, -1, -1, 0);
    a.playSound(14, voice, -1, -1, 1);
    timer_ = 0.0f;

    // The puppet's soft collision excludes the custom bits 2 | 4 (vt+0xE0 -> 0x100130C0)
    if (p) p->softColGet()->excludedSet(6, 0);
}

i32 BehaviourCrouchIn::update(f32 dt, bool abort) {
    // 0x100FDB70
    if (!area_) return kFailed;
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();

    // The point: the area's anchor on the ground (−0.9, vt+0x60), 0.1 m into the crawl direction
    core::Vec3 pt = area_->point();  // vt+0x70
    pt.z = pt.z - area_->pointHeight();
    core::Vec3 d = area_->direction();  // vt+0x6C: Y'
    if (1e-07f < std::fabs(d.x) || 1e-07f < std::fabs(d.y) || 1e-07f < std::fabs(d.z)) {
        const f32 n = 1.0f / std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);
        d = {d.x * n, d.y * n, d.z * n};
    }

    const core::Vec3 f{d.x * -1.0f, d.y * -1.0f, d.z * -1.0f};  // the crawl direction
    core::Vec3 s{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(f.z) - 1.0f)) {
        const f32 mx = f.x * -1.0f;
        const f32 n = 1.0f / std::sqrt(f.y * f.y + mx * mx);
        s = {f.y * n, mx * n, n * 0.0f};
    }

    const core::Vec3 u{s.y * f.z - s.z * f.y, s.z * f.x - s.x * f.z, s.x * f.y - s.y * f.x};
    pt = {pt.x + f.x * 0.1f, pt.y + f.y * 0.1f, f.z * 0.1f + pt.z};

    // The view pitches toward 3 m ahead of the anchor (from the eye) at most π rad/s, about the
    // actor's X
    const core::Vec3 anchor = area_->point();
    const core::Vec3 look{anchor.x - d.x * 3.0f, anchor.y - d.y * 3.0f, anchor.z - d.z * 3.0f};
    const core::Vec3 eye = a.eye();  // vt+0x5C
    core::Vec3 v{look.x - eye.x, look.y - eye.y, look.z - eye.z};
    core::Mat4 am;

    a.object->matrixGetM44(&am);
    core::Vec3 cur = p ? p->look() : core::Vec3{am.m[4], am.m[5], am.m[6]};
    if (1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z)) {
        const f32 n = 1.0f / std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z);
        v = {n * v.x, v.y * n, n * v.z};
        const f32 diff = std::asin(cur.z) - std::asin(v.z);
        if (1e-07f < std::fabs(diff)) {
            const core::Vec3 x{am.m[0], am.m[1], am.m[2]};  // the actor object's vt+0x24
            cur = rotateCW(cur, moveToward0(diff, dt * 3.1415927f), x);  // FUN_103016D0
        }
    }

    // The command: to the point within 1e-4, arriving at the current speed's share of the
    // maximum (the area's vt+0x64 is −1), cruising at the maximum; facing the crawl direction (not
    // at once) with the area's up; the look
    f32 ratio = area_->approachSpeedRatio();
    if (ratio < 0.0f) ratio = a.maxSpeed() <= 0.0001f ? 0.0f : a.speed() / a.maxSpeed();
    EntityCommand c;
    CommandSpeed arrive;
    arrive.factor2(ratio);
    c.goTo(pt, 0.0001f, arrive);  // 0x1025A420
    c.speed.factor2(1.0f);
    c.sight.direction(f);
    c.sight.up = u;  // 0x1025A4A0
    c.look.direction(cur);
    a.commandSubmit(c);
    bool arrived;
    if (ratio == 0.0f) {
        arrived = a.reached(pt, u, 0.001f);
    } else {
        const core::Vec3 prev{pt.x - f.x, pt.y - f.y, pt.z - f.z}, next{f.x + pt.x, f.y + pt.y, f.z + pt.z};
        arrived = a.reachedOnPath(prev, pt, next, u, ratio * 0.2f);
    }

    i32 r;
    if (!arrived) {
        r = 1.0f < timer_ ? kFailed : kRunning;  // gives up after 1 s
    } else {
        if (!a.facing(f, 0.0174533f)) {
            // More than 1° off: the actor object's sight and banking set (vt+0x30); the puppet's
            // +0xD4 too ([I] its reader isn't traced)
            a.object->sightBankingSet(&f, &u);
        }

        // (the command's look set to v after the submit: never used)
        if (p) p->standTestRequest();  // vt+0x170
        r = kDone;
    }

    if (abort) r = kAborted;
    timer_ = timer_ + dt;
    return r;
}

i32 BehaviourCrouchIn::stop(i32 reason) {
    // 0x100F93D0
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (reason == kDone) {
        BehaviourHandle h;
        a.startResumable(h, kCrouched);  // 0x100F4550: Crouched
    } else {
        // Gave up (2) or aborted (3): stand up, out of the area; the weapon raised only for 2
        // (docs/known-bugs.md)
        if (p) {
            p->standTestRequest();  // vt+0x170
            p->requestStand();      // vt+0x16C
        }

        a.crouchAreaClear();  // 0x100DD6E0
        if (reason == kFailed) a.raiseWeapon(true);
    }

    // The soft collision's excluded bits 6 cleared, then exit (nothing)
    if (p) p->softColGet()->excludedSet(0, 6);
    exit(reason == kAborted);
    return reason;
}

}  // namespace rabbids
