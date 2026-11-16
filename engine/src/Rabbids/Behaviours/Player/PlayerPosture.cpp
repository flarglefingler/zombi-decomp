#include "Rabbids/Behaviours/Player/PlayerPosture.h"

#include <cmath>
#include <cstdio>

#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Gameplay/Interactive/interactive_objects_manager.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Gameplay/Traversal/slide_area.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Interactive/InteractiveBed.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

// PlayerPosture (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerPosture.cpp            (no class of its own)
//   PlayerPosture.cpp             (no class of its own)
//   PlayerPosture.cpp                (no class of its own)
//   PlayerPosture.cpp                (no class of its own)

namespace Rabbids {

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
    Gear::Vec3 pt = area_->point();  // vt+0x70
    pt.z = pt.z - area_->pointHeight();
    Gear::Vec3 d = area_->direction();  // vt+0x6C: Y'
    if (1e-07f < std::fabs(d.x) || 1e-07f < std::fabs(d.y) || 1e-07f < std::fabs(d.z)) {
        const f32 n = 1.0f / std::sqrt((d.y * d.y + d.x * d.x) + d.z * d.z);
        d = {d.x * n, d.y * n, d.z * n};
    }

    const Gear::Vec3 f{d.x * -1.0f, d.y * -1.0f, d.z * -1.0f};  // the crawl direction
    Gear::Vec3 s{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(f.z) - 1.0f)) {
        const f32 mx = f.x * -1.0f;
        const f32 n = 1.0f / std::sqrt(f.y * f.y + mx * mx);
        s = {f.y * n, mx * n, n * 0.0f};
    }

    const Gear::Vec3 u{s.y * f.z - s.z * f.y, s.z * f.x - s.x * f.z, s.x * f.y - s.y * f.x};
    pt = {pt.x + f.x * 0.1f, pt.y + f.y * 0.1f, f.z * 0.1f + pt.z};

    // The view pitches toward 3 m ahead of the anchor (from the eye) at most π rad/s, about the
    // actor's X
    const Gear::Vec3 anchor = area_->point();
    const Gear::Vec3 look{anchor.x - d.x * 3.0f, anchor.y - d.y * 3.0f, anchor.z - d.z * 3.0f};
    const Gear::Vec3 eye = a.eye();  // vt+0x5C
    Gear::Vec3 v{look.x - eye.x, look.y - eye.y, look.z - eye.z};
    Gear::Mat4 am;

    a.object->matrixGetM44(&am);
    Gear::Vec3 cur = p ? p->look() : Gear::Vec3{am.m[4], am.m[5], am.m[6]};
    if (1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z)) {
        const f32 n = 1.0f / std::sqrt((v.y * v.y + v.x * v.x) + v.z * v.z);
        v = {n * v.x, v.y * n, n * v.z};
        const f32 diff = std::asin(cur.z) - std::asin(v.z);
        if (1e-07f < std::fabs(diff)) {
            const Gear::Vec3 x{am.m[0], am.m[1], am.m[2]};  // the actor object's vt+0x24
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
        const Gear::Vec3 prev{pt.x - f.x, pt.y - f.y, pt.z - f.z}, next{f.x + pt.x, f.y + pt.y, f.z + pt.z};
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

// behaviour_crouched.cpp was not on CMake's -ffp-contract=off list (the rest of this file is): its code keeps the
// contraction it was built with, so `areaFind`'s sum of squares stays a fused multiply-add
#pragma clang fp contract(on)

void BehaviourCrouched::enter(bool) {
    // 0x100F7070: the weapon disabled for being crouched (+0xDE8 bit 4; the RELOAD prompt
    // refreshed as 0x100594B0 does, inline)
    PlayableActor& a = *actor_;
    area_ = a.crouchArea();  // +0xC90
    state_ = 0;
    raise_ = true;
    a.weaponFlagsSet(4);
}

void BehaviourCrouched::areaFind() {
    // 0x101060B0
    PlayableActor& a = *actor_;
    const AIManager* am = AIManager::instance();
    const InteractiveObjectsManager* m = am ? am->interactiveObjects() : nullptr;
    CrouchArea* best = nullptr;

    if (m) {
        const Gear::Vec3 p = a.object->posGet();
        f32 bestD = 3.402822e+38f;
        for (InteractiveTemplate* t : m->templatesOfType(2)) {
            auto* area = static_cast<CrouchArea*>(t);
            if (!area->crouchZone()) continue;
            if (g_AIFunctionTable->ZDE_OverlapBvPos(area->crouchZone(), &p) == 0) continue;
            const Gear::Vec3 o = area->object->posGet();
            const f32 d2 = (p.y - o.y) * (p.y - o.y) + (p.x - o.x) * (p.x - o.x) + (p.z - o.z) * (p.z - o.z);
            if (d2 < bestD) {
                best = area;
                bestD = d2;
            }
        }
    }

    a.crouchAreaInSet(best);
}

i32 BehaviourCrouched::update(f32, bool abort) {
    // 0x100FDAA0
    if (!area_) return kFailed;
    HumanPuppet* p = actor_->puppet();
    if (state_ == 0) {
        areaFind();
        if (p && p->canStand()) state_ = 1;  // vt+0x174: the headroom test passed
    } else if (state_ == 1) {
        if (p) p->requestStand();  // vt+0x16C
        return abort ? kAborted : kDone;
    }

    return abort ? kAborted : kRunning;
}

void BehaviourCrouched::exit(bool) {
    // 0x100F92D0: out of the area; alive (+0x1B4 > 0; dead: +0xC94 = 1): the weapon raised with
    // 0x48, PC_Fol_Crouch (74) again, the weapon in use's HUD state (0x10053DB0); the crouched
    // reason for the weapon off (the prompt refreshed as 0x100594F0 does, inline)
    PlayableActor& a = *actor_;
    a.crouchAreaClear();  // 0x100DD6E0
    const bool dead = !a.alive();
    if (raise_ && !dead) {
        a.raiseWeapon(true);
        SoundInstanceList list{{0}, 0};  // 0x1000D3F0
        a.playSound(74, list, -1, -1, 0);
        if (Weapon_Entity* w = a.weaponInUse()) w->hudStateUpdate();
    }

    a.weaponFlagsClear(4);
}

#pragma clang fp contract(off)  // back to the file's -ffp-contract=off (the slide's)

namespace {
constexpr i32 kSlideUnder = 0x100000A;
bool nonNull(Gear::Vec3 v) { return 1e-07f < std::fabs(v.x) || 1e-07f < std::fabs(v.y) || 1e-07f < std::fabs(v.z); }
// (moveToward0, FUN_100113D0: the crouch-in's, above: the slide's file had the same one)
}  // namespace

void BehaviourSlide::enter(bool) {
    // 0x100F8230: the weapon lowered (0x100E5A40 at 1.5: 49), the look kept (the puppet's vt+0xFC,
    // the object's sight without one), the soft collision's excluded bits 6 (puppet vt+0xE0(6, 0)),
    // the walk-in
    PlayableActor& a = *actor_;
    a.lowerWeapon(1.5f);
    if (HumanPuppet* p = a.puppet()) {
        lookStart_ = p->look();
        p->softColGet()->excludedSet(6, 0);
    } else {
        Gear::Mat4 m;
        a.object->matrixGetM44(&m);
        lookStart_ = {m.at(0, 1), m.at(1, 1), m.at(2, 1)};
    }

    state_ = 0;
}

i32 BehaviourSlide::update(f32 dt, bool abort) {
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

i32 BehaviourSlide::walkIn() {
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();

    // The point brought down by 0.6 (vt+0x70 − vt+0x60); f, through the area (−Y), and its frame
    Gear::Vec3 t = area_->point();
    t.z = t.z - area_->pointHeight();
    Gear::Vec3 D = area_->direction();  // vt+0x6C: toward the player
    if (nonNull(D)) {
        const f32 n = 1.0f / std::sqrt((D.y * D.y + D.x * D.x) + D.z * D.z);
        D = {n * D.x, n * D.y, n * D.z};
    }

    const Gear::Vec3 f{D.x * -1.0f, D.y * -1.0f, D.z * -1.0f};
    Gear::Vec3 x{1, 0, 0};  // DAT_1035C0D0
    if (1e-07f < std::fabs(std::fabs(f.z) - 1.0f)) {
        const f32 mx = f.x * -1.0f;
        const f32 n = 1.0f / std::sqrt(f.y * f.y + mx * mx);
        x = {n * f.y, n * mx, n * 0.0f};
    }

    const Gear::Vec3 up{x.y * f.z - x.z * f.y, x.z * f.x - x.x * f.z, x.x * f.y - x.y * f.x};

    // The stand point: 1 m back from it
    const Gear::Vec3 s{t.x - f.x, t.y - f.y, t.z - f.z};

    // The look: toward 6 m beyond the area's object (from the eye, PA vt+0x5C), slerped from the
    // kept one by the weapon's lowering (0 while it's asked for, its ratio while it plays, 1 after)
    const Gear::Vec3 o = area_->object->posGet();
    const Gear::Vec3 eye = a.eye();
    Gear::Vec3 v{(o.x - D.x * 6.0f) - eye.x, (o.y - D.y * 6.0f) - eye.y, (o.z - D.z * 6.0f) - eye.z};
    Gear::Vec3 look;

    if (p) {
        look = p->look();
    } else {
        Gear::Mat4 m;
        a.object->matrixGetM44(&m);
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
    EntityCommand c;
    CommandSpeed arrive;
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
        const Gear::Vec3 prev{s.x - f.x, s.y - f.y, s.z - f.z}, next{f.x + s.x, f.y + s.y, f.z + s.z};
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
        a.object->sightBankingSet(&f, &up);
    }

    // The slide's action (0x1025BF90(0x100000A, 0, 1)), the area used (vt+0xC8: locked to the
    // player), the head sphere off (0x102723F0(1))
    p->playGenericAction(kSlideUnder, false, true, 0);
    area_->use(a.player());
    p->zdmOff(1);
    state_ = 1;

    return kRunning;
}

i32 BehaviourSlide::slide(f32 dt) {
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (!p) return kRunning;

    // The look's pitch back to the body's sight's at most π/2 rad/s, about the actor's X
    Gear::Mat4 m;
    a.object->matrixGetM44(&m);
    const f32 sightZ = m.at(2, 1);  // vt+0x2C
    Gear::Vec3 look = p->look();
    const f32 diff = std::asin(look.z) - std::asin(sightZ);

    if (1e-07f < std::fabs(diff)) {
        const Gear::Vec3 X{m.at(0, 0), m.at(1, 0), m.at(2, 0)};  // vt+0x24
        look = rotateCW(look, moveToward0(diff, dt * 1.5707964f), X);  // FUN_103016D0
    }

    EntityCommand c;
    c.look.direction(look);
    a.commandSubmit(c);

    // Done once the action the generic one maps to (0x100D14C0, −1 without a map) has played
    const i32 act = p->genericLookup(kSlideUnder);
    if (!p->actions().pending(act) && p->actions().notPlaying(act)) return kDone;
    return kRunning;
}

void BehaviourSlide::exit(bool aborted) {
    // 0x100FA2F0: the area's use over (vt+0xCC), the head sphere on (0x10272520(1)), the weapon
    // raised (0x100E5870(1): with 0x48), the soft collision's bits 6 back (vt+0xE0(0, 6))
    PlayableActor& a = *actor_;
    area_->endUse(aborted);
    if (HumanPuppet* p = a.puppet()) p->zdmOn(1);
    a.raiseWeapon(true);
    if (HumanPuppet* p = a.puppet()) p->softColGet()->excludedSet(0, 6);
}

namespace {

// The actor's game player's controller (+0x328 -> +0x34), whose action set the sleep switches
// (0x10196A90)
PlayerManager* controllerOf(PlayableActor* actor) {
    Player* player = actor ? actor->player() : nullptr;
    return player ? player->controller : nullptr;
}

}  // namespace

InteractiveBed* BehaviourSleep::bed() const {
    // SCR_ObjRefResolve(+0xC) -> 0x100F45A0: the object's class-0x45 instances in rank order, the
    // first that is a rabbids::InteractiveBed (0x31DDF48F)
    OBJ* o = bed_ ? g_AIFunctionTable->SCR_ObjRefResolve(bed_) : nullptr;
    return o ? instanceOf<InteractiveBed>(o) : nullptr;
}

void BehaviourSleep::enter(bool) {
    // 0x100F81A0 (the DLL calls the game manager's HUD without testing it; in play there's one)
    if (Hud* hud = gameHud()) hud->fadeDisplay(1);  // 0x1012EC70(1)
    if (PlayerManager* c = controllerOf(actor_)) c->actionSetSet(3);  // 0x10196A90(3)
    time_ = 0;
    done_ = false;
    if (InteractiveBed* b = bed()) {
        b->onSet(false);        // +0x338
        b->cineApplySet(true);  // 0x1017CA40
    }
}

void BehaviourSleep::oneShot() {
    // 0x100F5150
    if (done_) return;
    done_ = true;
    InteractiveBed* b = bed();
    if (!b || !actor_) return;
    actor_->refill();  // (owner vt+0x12C) 0x1001E290

    // With the AI manager's DRC manager (+0x5C) and its application 0x18 (0x102AABF0): the current
    // place the macro map's shelter (0x10215A10(0x14))
    if (DRCManager* drc = DRCManager::instance())
        if (APPMacroMap* map = drc->macroMap()) map->shelterSet(20);
    Universe* u = Universe::instance();
    if (!u) return;
    SaveManager& saves = u->saves();  // (universe +0xA4)
    saves.snapshot();                 // 0x101C0020

    // The bed's resume state (0x101B1F40 on +0x320, with the object's vt+0xC) and the game flow's
    // map (+0x10CC -> +0xA8) kept (0x101BFC20), then the profile's save asked (0x101BE7D0)
    saves.resumeSet(b->resumeWog(), u->gameFlow().mapId());
    saves.requestProfileSave();
    FlowEvent e{FlowEvent::kNote};  // (tools: the flow's log, Rabbids/Flow/flow_log.h)
    std::snprintf(e.text, sizeof(e.text), "%s", "save: slept at a bed");
    flowLogAdd(e);
}

i32 BehaviourSleep::update(f32 dt, bool abort) {
    // 0x101030C0
    time_ = dt + time_;
    const Universe* u = Universe::instance();
    if (u && u->saves().savingProfile()) return kRunning;  // 0x101BD1F0
    if (!actor_) return kRunning;  // (owner vt+0x12C: the bed starts it on the player's actor)
    if (time_ < actor_->sleepTime()) return abort ? kAborted : kRunning;  // +0x384 m_SleepTime
    if (!done_) {
        oneShot();
        return kRunning;
    }

    // Done once the bed's cinematic is (0x1017C880), or without the bed
    InteractiveBed* b = bed();
    return b && !b->cineReady() ? kRunning : kDone;
}

i32 BehaviourSleep::stop(i32) {
    // 0x100FA230
    if (InteractiveBed* b = bed()) {
        b->cineApplySet(false);  // 0x1017CA60
        b->onSet(true);          // +0x338
    }

    if (PlayerManager* c = controllerOf(actor_)) c->actionSetSet(0);  // 0x10196A90(0)
    if (Hud* hud = gameHud()) hud->fadeDisplay(0);              // 0x1012EC70(0)
    return done_ ? kDone : kFailed;
}

}  // namespace Rabbids
