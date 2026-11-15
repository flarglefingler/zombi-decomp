#include "rabbids/behaviours/player/behaviour_slide.h"

#include <cmath>

#include "rabbids/entity/entity_command.h"
#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/gpe/slide_area.h"
#include "rabbids/vector.h"

namespace rabbids {

namespace {
constexpr i32 kSlideUnder = 0x100000A;
bool nonNull(core::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }
f32 moveToward0(f32 to, f32 maxStep) {
    // FUN_100113D0(0, to, maxStep)
    if (maxStep < std::fabs(to - 0.0f)) return 0.0f <= to - 0.0f ? maxStep * 1.0f + 0.0f : maxStep * -1.0f + 0.0f;
    return to;
}
}  // namespace

void zd_BehaviourSlide::enter(bool) {
    // 0x100F8230: the weapon lowered (0x100E5A40 at 1.5: 49), the look kept (the puppet's vt+0xFC,
    // the object's sight without one), the soft collision's excluded bits 6 (puppet vt+0xE0(6, 0)),
    // the walk-in
    PlayableActor& a = *actor_;
    a.lowerWeapon(1.5f);
    if (HumanPuppet* p = a.puppet()) {
        lookStart_ = p->look();
        p->softColGet()->excludedSet(6, 0);
    } else {
        core::Mat4 m;
        a.object->zd_MatrixGetM44(&m);
        lookStart_ = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    }

    state_ = 0;
}

i32 zd_BehaviourSlide::update(f32 dt, bool abort) {
    // 0x10103170: 2 without an area; 3 whenever aborted
    if (!area_) return kFailed;
    i32 r = kRunning;
    if (state_ == 0)
        r = walkIn();
    else if (state_ == 1)
        r = slide(dt);
    if (abort) return kAborted;

    return r;
}

i32 zd_BehaviourSlide::walkIn() {
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();

    // The point brought down by 0.6 (vt+0x70 − vt+0x60); f, through the area (−Y), and its frame
    core::Vec3 t = area_->point();
    t.z = t.z - area_->pointHeight();
    core::Vec3 D = area_->direction();  // vt+0x6C: toward the player
    if (nonNull(D)) {
        const f32 n = 1.0f / std::sqrt((D.y * D.y + D.x * D.x) + D.z * D.z);
        D = {n * D.x, n * D.y, n * D.z};
    }

    const core::Vec3 f{D.x * -1.0f, D.y * -1.0f, D.z * -1.0f};
    core::Vec3 x{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(f.z) - 1.0f)) {
        const f32 mx = f.x * -1.0f;
        const f32 n = 1.0f / std::sqrt(f.y * f.y + mx * mx);
        x = {n * f.y, n * mx, n * 0.0f};
    }

    const core::Vec3 up{x.y * f.z - x.z * f.y, x.z * f.x - x.x * f.z, x.x * f.y - x.y * f.x};

    // The stand point: 1 m back from it
    const core::Vec3 s{t.x - f.x, t.y - f.y, t.z - f.z};

    // The look: toward 6 m beyond the area's object (from the eye, PA vt+0x5C), slerped from the
    // kept one by the weapon's lowering (0 while it's asked for, its ratio while it plays, 1 after)
    const core::Vec3 o = area_->object->zd_PosGet();
    const core::Vec3 eye = a.eye();
    core::Vec3 v{(o.x - D.x * 6.0f) - eye.x, (o.y - D.y * 6.0f) - eye.y, (o.z - D.z * 6.0f) - eye.z};
    core::Vec3 look;

    if (p) {
        look = p->look();
    } else {
        core::Mat4 m;
        a.object->zd_MatrixGetM44(&m);
        look = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    }

    if (nonNull(v)) {
        const f32 n = 1.0f / std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z);
        v = {n * v.x, n * v.y, n * v.z};
        if (1e-07f < std::fabs(std::asin(look.z) - std::asin(v.z))) {
            f32 k = 1.0f;
            if (a.lowerPending())
                k = 0.0f;
            else if (a.lowering() && p)
                k = p->actions().nodeRatio(-1);  // 0x10273260(−1)
            look = vecSlerp(lookStart_, v, k, true);  // FUN_10300CA0
        }
    }

    // The command: to the stand point within 1e-4, arriving at the current speed's share of the
    // maximum (vt+0x64 is −1), cruising at the maximum; facing f with the frame's up; the look
    f32 ratio = area_->approachSpeedRatio();
    if (ratio < 0.0f) ratio = a.maxSpeed() <= 0.0001f ? 0.0f : a.speed() / a.maxSpeed();
    zd_EntityCommand c;
    zd_CommandSpeed arrive;
    arrive.factor2(ratio);
    c.goTo(s, 0.0001f, arrive);  // 0x1025A420
    c.speed.factor2(1.0f);
    c.sight.direction(f);
    c.sight.up = up;  // 0x1025A4A0
    c.look.direction(look);
    a.commandSubmit(c);

    // Arrived (within 0.2 × the ratio on the path through it, and facing f within 0.2 rad; at once
    // within 1e-3 when standing)
    bool arrived;
    if (ratio == 0.0f) {
        arrived = a.reached(s, up, 0.001f);
    } else {
        const core::Vec3 prev{s.x - f.x, s.y - f.y, s.z - f.z}, next{f.x + s.x, f.y + s.y, f.z + s.z};
        arrived = a.reachedOnPath(prev, s, next, up, ratio * 0.2f) && a.facing(f, 0.2f);
    }

    if (!arrived || !p) return kRunning;

    // The weapon: the lowering still asked for, or done, or past 0.7 of it (0x100E6DC0, 0x100E6D30,
    // 0x100E6D90 and 0x10273260)
    if (!a.lowerPending() && !a.loweredOrNone() && !(a.lowering() && 0.7f < p->actions().nodeRatio(-1)))
        return kRunning;
    if (!a.facing(f, 0.0174533f)) {
        // More than 1° off: the actor object's sight and banking set (vt+0x30); the puppet's +0xD4
        // too ([I] its reader isn't traced, as CrouchIn's)
        a.object->zd_SightBankingSet(&f, &up);
    }

    // The slide's action (0x1025BF90(0x100000A, 0, 1)), the area used (vt+0xC8: locked to the
    // player), the head sphere off (0x102723F0(1))
    p->playGenericAction(kSlideUnder, false, true, 0);
    area_->use(a.player());
    p->zdmOff(1);
    state_ = 1;

    return kRunning;
}

i32 zd_BehaviourSlide::slide(f32 dt) {
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (!p) return kRunning;

    // The look's pitch back to the body's sight's at most π/2 rad/s, about the actor's X
    core::Mat4 m;
    a.object->zd_MatrixGetM44(&m);
    const f32 sightZ = m.at(2, 1);  // vt+0x2C
    core::Vec3 look = p->look();
    const f32 diff = std::asin(look.z) - std::asin(sightZ);

    if (1e-07f < std::fabs(diff)) {
        const core::Vec3 X{m.at(0, 0), m.at(1, 0), m.at(2, 0)};  // vt+0x24
        look = rotateCW(look, moveToward0(diff, dt * 1.5707964f), X);  // FUN_103016D0
    }

    zd_EntityCommand c;
    c.look.direction(look);
    a.commandSubmit(c);

    // Done once the action the generic one maps to (0x100D14C0, −1 without a map) has played
    const i32 act = p->genericLookup(kSlideUnder);
    if (!p->actions().pending(act) && p->actions().zd_NotPlaying(act)) return kDone;
    return kRunning;
}

void zd_BehaviourSlide::exit(bool aborted) {
    // 0x100FA2F0: the area's use over (vt+0xCC), the head sphere on (0x10272520(1)), the weapon
    // raised (0x100E5870(1): with 0x48), the soft collision's bits 6 back (vt+0xE0(0, 6))
    PlayableActor& a = *actor_;
    area_->endUse(aborted);
    if (HumanPuppet* p = a.puppet()) p->zdmOn(1);
    a.raiseWeapon(true);
    if (HumanPuppet* p = a.puppet()) p->softColGet()->excludedSet(0, 6);
}

}  // namespace rabbids
