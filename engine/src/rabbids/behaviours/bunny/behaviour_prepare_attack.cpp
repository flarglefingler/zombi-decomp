#include "rabbids/behaviours/bunny/behaviour_prepare_attack.h"

#include <cmath>

#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/curves.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {
// The target's playable actor (SCR_ObjRefResolve, OBJ_MDFGet class 0x45, its vt+0x12C), null
// when gone or not a player
PlayableActor* playableOf(zd_OBJRef* ref) { return dynamic_cast<PlayableActor*>(zd_EntityOfRef(ref)); }
}  // namespace

void zd_BehaviourPrepareAttack::configure(const Entity* target, i32 generic, i32 variant, i32 avoidType, f32 window,
                                          f32 qteStart, f32 distance, f32 angleDeg, f32 height, bool debug) {
    // 0x100AB990
#pragma clang fp contract(off)
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
    distance_ = distance;
    generic_ = generic;
    angle_ = angleDeg * 0.017453292f;
    variant_ = variant;
    height_ = height;
    avoidType_ = avoidType;
    window_ = window;
    debug_ = debug;
    qteStart_ = qteStart;
}

void zd_BehaviourPrepareAttack::enter(bool resumed) {
    // 0x100AB0B0
    BaseEnemy_Puppet* p = puppet();

    // 0x1025BDF0 -> 0x10273300: the length of the kit action the generic action gives (0 without a
    // puppet or its map)
    duration_ = p ? p->actionDuration(p->genericLookup(generic_)) : 0.0f;
    rate_ = duration_ / window_;
    if (p) p->speedCategorySet(2);  // 0x100D01D0
    if (generic_ != -1 && p) {
        p->playGenericAction(generic_, false, false, 0);  // 0x1025BF90
        p->actions().genericSpeedSet(generic_, rate_);  // 0x1025BF30 -> 0x102735F0
    }

    timer_ = 0.0f;
    prompted_ = false;
    decided_ = false;
    result_ = 0;
    if (resumed) target_ = nullptr;
}

bool zd_BehaviourPrepareAttack::inAngle(core::Vec3 zombie, core::Vec3 target) const {
    // 0x100AAFA0
#pragma clang fp contract(off)
    if (!(std::fabs(target.z - zombie.z) < height_)) return false;
    const core::Vec3 s = actor().object->zd_SightGet();  // vt+0x2C
    f32 x = target.x - zombie.x, y = target.y - zombie.y, z = 0.0f;
    if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y)) {
        const f32 k = 1.0f / std::sqrt(y * y + x * x);
        x = k * x;
        y = k * y;
        z = k * 0.0f;
    }

    return std::cos(angle_) <= y * s.y + x * s.x + s.z * z;
}

i32 zd_BehaviourPrepareAttack::update(f32 dt, bool) {
    // 0x100AB270
#pragma clang fp contract(off)
    i32 ret = 0;
    timer_ = dt + timer_;
    if (!target_) return kFailed;
    Actor& a = actor();
    PlayableActor* pa = playableOf(target_);
    if (!pa) return kFailed;
    const bool alive = 0.0f < pa->health();  // +0x1B4
    BaseEnemy_Puppet* p = puppet();
    const bool crawling = p && p->category(4);  // (vt+0x94(0): its own puppet) 0x102720B0(4)

    // The dodge's prompt for the types with the push, once its start is reached
    if (!prompted_ && !crawling && (avoidType_ == 4 || avoidType_ == 5 || avoidType_ == 6 || avoidType_ == 7) &&
        qteStart_ <= timer_) {
        pa->avoidWindowOpen();  // 0x100E3130
        prompted_ = true;
    }

    if (!((timer_ < window_ && alive) || decided_)) {
        const core::Vec3 zp = a.object->zd_PosGet();
        const core::Vec3 tp = pa->object->zd_PosGet();
        const f32 dx = zp.x - tp.x, dy = zp.y - tp.y, dz = zp.z - tp.z;
        const bool beyond = distance_ * distance_ <= dy * dy + dx * dx + dz * dz;
        bool avoided = false;
        bool close = false;  // the dodge's window closed (0x100DF170) unless crawling

        switch (avoidType_) {
            case 1:
                avoided = beyond;
                break;
            case 2:
                avoided = !inAngle(zp, tp);
                break;
            case 3:
                avoided = beyond || !inAngle(zp, tp);
                break;
            case 4:
                avoided = pa->avoidTake();
                close = true;
                break;  // 0x100AAF50
            case 5:
                avoided = pa->avoidTake() || !inAngle(zp, tp);
                close = true;
                break;
            case 6:
                avoided = pa->avoidTake() || beyond;
                close = true;
                break;
            case 7:
                avoided = pa->avoidTake() || !inAngle(zp, tp) || beyond;
                close = true;
                break;
            default:
                break;
        }

        if (close && !crawling) pa->avoidWindowClose();  // 0x100DF170

        // (0x1006E130: the actor's AI model fetched, nothing done)
        auto* det = dynamic_cast<ActorDetector*>(&a);
        const bool sight = det && det->lineOfSight(*pa, 3.1415927f);  // 0x10097AB0(π)
        if (!avoided && pa->attackable(a.object) && alive && sight)  // 0x100DCF70
            result_ = 1;
        else
            result_ = 2;
        decided(pa);  // vt+0x38
        decided_ = true;
    }

    if (decided_ && window_ <= timer_) finish(&ret);  // vt+0x3C

    // Facing the target: sight and look at it (0x1000CBA0, 0x1025A4E0 twice), submitted (0x1025B880)
    if (zd_EntityOfRef(target_)) {
        zd_EntityCommand c;
        c.sight.entity(pa);
        c.look.entity(pa);
        a.commandSubmit(c);
    }

    // The turn's rate: m_PrepareGrab_RotationSpeedCoeffCurve at the timer into the steering's sight
    // scale (+0x218). (MTH_FloatCurveMarkerSet first: the curve editor's marker, not mirrored)
    auto* bunny = dynamic_cast<BunnyActor*>(&a);
    if (p && bunny && bunny->prepareTurnCurve())
        p->steeringMutable().sightScaleSet(g_AIFunctionTable->MTH_FloatCurve(bunny->prepareTurnCurve(), timer_));

    // (+0x31C: the debug display of the dodge's cone, 0x100AA9F0: not mirrored)
    return ret;
}

void zd_BehaviourPrepareAttack::decided(PlayableActor* target) {
    if (id() != 0x3B || result_ != 2) return;  // the punch's 0x10272340 does nothing

    // 0x100AAC50: the miss
    generic_ = variant_ == 1 ? 0x2000007 : 0x2000002;

    // 0x100AAD90: the player's camera shakes by the side the zombie is on (0x100E31B0). Then the
    // target's playable actor (vt+0x12C) queues m_Rumble_GrabNearly (+0xB0C..+0xB24 to
    // 0x102BE6B0, 0x100AACD6)
    if (target) {
        target->grabNearlyShake(actor().object->zd_PosGet());
        target->rumbleGrabNearly();
    }

    if (BaseEnemy_Puppet* p = puppet()) p->playGenericAction(generic_, false, false, 0);  // 0x1025BF90
    if (auto* bunny = dynamic_cast<BunnyActor*>(&actor())) bunny->rageMissedGrab();  // 0x10098380
}

void zd_BehaviourPrepareAttack::finish(i32* ret) {
    if (id() != 0x3B) {
        *ret = result_;  // 0x100AAD70
        return;
    }

    // 0x100AAD00
    if (result_ == 1) {
        *ret = 1;
        return;
    }

    BaseEnemy_Puppet* p = puppet();
    if (!p || p->actions().genericDone(generic_)) {  // 0x1025BEA0
        *ret = result_;
        if (auto* bunny = dynamic_cast<BunnyActor*>(&actor())) {
            bunny->idleExtraSet(bunny->prepareGrabCoolDown());  // +0xE54
            bunny->grabCoolDownOverSet(bunny->prepareGrabCoolDown() <= 0.0f);  // +0xE58
        }
    }
}

void zd_BehaviourPrepareAttack::exit(bool aborted) {
    // 0x100AB170
    zd_BehaviourPathMove::exit(aborted);  // 0x100A78A0
    BaseEnemy_Puppet* p = puppet();
    if (p) p->steeringMutable().sightScaleSet(1.0f);
    if (generic_ != -1 && p) p->stopGenericAction(generic_);  // 0x1025BFE0
    if (PlayableActor* pa = playableOf(target_)) {
        if (p && p->category(4)) return;  // (the target's puppet and its own: a crawler leaves it)
        pa->avoidWindowClose();           // 0x100DF170
    }
}

}  // namespace rabbids
