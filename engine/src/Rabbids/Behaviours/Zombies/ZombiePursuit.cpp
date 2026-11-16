#include "Rabbids/Behaviours/Zombies/ZombiePursuit.h"

#include <cmath>

#include "Rabbids/Zombies/BaseEnemy_Puppet.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/Random.h"
#include "Rabbids/Math/Curves.h"

// ZombiePursuit (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ZombiePursuit.cpp                (no class of its own)
//   ZombiePursuit.cpp        (no class of its own)
//   ZombiePursuit.cpp        (no class of its own)
//   ZombiePursuit.cpp       (no class of its own)

namespace Rabbids {

void BehaviourChase::chaseVoiceAt(BunnyActor& owner, Entity& target, BaseEnemy_Puppet& puppet) {
    // 0x100A0B90, after the first switch to category 2 (0x100D01D0): voice item 7 on the puppet's
    // own list (0x10274E90) when the target's actor (vt+0xAC) has its third-person puppet in
    // (vt+0x94(2)) or is off the screen of its game player's main view (CAM_View3Dto2D at the
    // zombie's position: behind the camera, or past the screen's left or right edge; the height
    // isn't tested), and not in versus play (game flag bit 6) with an owner of type 0x23
    Entity* actor = target.actorGet();
    if (!actor) return;
    bool offScreen = false;
    Puppet* targetPuppet = actor->puppet();
    if (targetPuppet && targetPuppet->puppetOfKind(2)) {
        offScreen = true;
    } else {
        const auto* playable = dynamic_cast<PlayableActor*>(actor);
        const Player* gamePlayer = playable ? playable->player() : nullptr;
        if (!gamePlayer || !gamePlayer->view) return;
        const Gear::Vec3 zombiePosition = owner.object->posGet();
        Gear::Vec3 screen{};
        g_AIFunctionTable->CAM_View3Dto2D(gamePlayer->view->index, &zombiePosition, &screen);
        offScreen = screen.z < 0.0f || screen.x < 0.0f || 1.0f < screen.x;
    }

    const GameFlow* flow = GameFlow::instance();
    const bool versus = flow && (flow->flags() & GameFlow::kFlagMultiplayer) && owner.type() == 0x23;
    if (offScreen && !versus) puppet.playSound(7, puppet.ownSounds(), -1, -1, 0);
}

i32 BehaviourChase::update(f32 dt, bool abort) {
    // 0x100A0B90
#pragma clang fp contract(off)
    const i32 r = BehaviourPathMove::update(dt, abort);
    Entity* target = command_.targetEntity();
    auto* a = dynamic_cast<BunnyActor*>(owner_);

    if (a && target) a->chaseFlagSet(target, complete_);  // 0x10258C20
    BaseEnemy_Puppet* p = puppet();
    if (!p || command_.targetType != 3 || !target || !a) return kFailed;
    const Gear::Vec3 ap = a->object->posGet();
    const Gear::Vec3 tp = target->object->posGet();
    const f32 x = tp.x - ap.x, y = tp.y - ap.y, z = tp.z - ap.z;
    f32 d = 0.0f;

    if (0.001f < std::fabs(x) || 0.001f < std::fabs(y) || 0.001f < std::fabs(z)) d = std::sqrt(y * y + x * x + z * z);
    const i32 cat = p->speedCategory();  // +0x944
    speedCategory_ = cat;
    if (d < a->aggressiveRadius())
        speedCategory_ = 2;
    else if (a->normalRadius() < d)
        speedCategory_ = 1;
    if (speedCategory_ != cat && p->speedCategorySet(speedCategory_)) chaseVoiceAt(*a, *target, *p);

    return r;
}

void BehaviourMoveAndPlay::configure(const EntityCommand& command, i32 speedCategory, i32 generic, i32 soundItem,
                                     Gear::Vec3 sight) {
    // 0x100AA870
    BehaviourPathMove::configure(command, speedCategory, speedCategory != 0);
    generic_ = generic;
    soundItem_ = soundItem;
    sight_ = sight;
}

void BehaviourMoveAndPlay::enter(bool resumed) {
    // 0x100AA610
    BehaviourPathMove::enter(resumed);
    phase_ = 1;
    if (soundItem_ != -1)
        if (Puppet* p = owner_ ? owner_->puppet() : nullptr) p->playSound(soundItem_, p->ownSounds(), -1, -1, 0);
}

void BehaviourMoveAndPlay::face() {
    // 0x100AA4D0
    if (sight_.x == 0.0f && sight_.y == 0.0f && sight_.z == 0.0f) {
        // A fresh command with the sight and the look of the one it was given (0x10259CA0 twice)
        EntityCommand o;
        o.sight = command_.sight;
        o.look = command_.look;
        EntityCommand c;
        c.merge(o);
        owner_->commandSubmit(c);  // 0x1025B880

        return;
    }

    if (BaseEnemy_Puppet* p = puppet()) p->pendingSightSet(sight_);  // +0xD4
}

i32 BehaviourMoveAndPlay::update(f32 dt, bool abort) {
    // 0x100AA6B0
    if (abort) return kAborted;
    i32 r = kRunning;
    if (phase_ == 1) {
        r = BehaviourPathMove::update(dt, false);
        if (r == kDone) {
            phase_ = 2;
            r = kRunning;
        }
    }

    if (phase_ != 2) {
        if (phase_ == 3) {
            BaseEnemy_Puppet* p = puppet();
            if (!p || p->actions().genericDone(generic_)) return kDone;  // 0x1025BEA0
            face();
        }

        return r;
    }

    if (generic_ == -1) return kDone;
    face();
    if (BaseEnemy_Puppet* p = puppet()) {
        p->playGenericAction(generic_, false, false, 0);  // 0x1025BF90
        kitAction_ = p->actions().kitAction();
    }

    phase_ = 3;
    return r;
}

void BehaviourMoveAndPlay::exit(bool aborted) {
    // 0x100AA670
    BehaviourPathMove::exit(aborted);
    if (!keepGeneric_ && generic_ != -1 && phase_ == 3)
        if (BaseEnemy_Puppet* p = puppet()) p->stopGenericAction(generic_);  // 0x1025BFE0
}

namespace {
const ScriptPhase* phaseOf(const Actor* a, u32 i) {
    auto* b = dynamic_cast<const BunnyActor*>(a);
    return b && i < b->phases().size() ? &b->phases()[i] : nullptr;
}
}  // namespace

void BehaviourScriptedMove::configure(const EntityCommand& command, i32 speedCategory, i32 animation, i32 stance,
                                      bool ragdoll, Gear::Vec3 sight, u32 phase) {
    // 0x100ADED0
    BehaviourMoveAndPlay::configure(command, speedCategory, animation, -1, sight);
    phaseIndex_ = phase;
    stance_ = stance;
    ragdoll_ = ragdoll;
}

void BehaviourScriptedMove::enter(bool resumed) {
    // 0x100ADA60
    BaseEnemy_Puppet* p = puppet();
    if (p) {
        p->categorySet(stance_);  // vt+0x120

        // Crawling with no leg missing (0x10266E60): a leg cut off (0x102663C0), drawn with the
        // generator: the right one when its value is even, else the left
        if (p->category(4) && !p->effects().legCut()) {
            const u32 v = g_zd_Random.step();
            p->effects().cut(v % 2 != 1 ? 0x863D09FCu : 0x060DF401u);
        }
    }

    BehaviourMoveAndPlay::enter(resumed);  // 0x100AA610
    const ScriptPhase* ph = phaseOf(owner_, phaseIndex_);  // (0x10093B80: a copy)
    if (owner_ && ph && !ph->cutAnimOnHit) owner_->behavioursMutable().maskSet(owner_->behaviours().mask() & ~4u);
    if (p && p->category(2)) {
        // A dead body's stance: the actor's health to 0 (vt+0xE0(0, 0, 1)), its +0x2C4 cleared
        // (0x10254E80), the generic action kept at the exit (+0x31C), the actor's +0xE8A (its time
        // dead waits for the ragdoll, BunnyActor vt+0x184)
        owner_->healthSet(0.0f, false, true);
        keepGeneric_ = true;
        if (auto* b = dynamic_cast<BunnyActor*>(owner_)) b->deadStanceSet();
    }

    if (ragdoll_ && p) {
        // The puppet in category 2, its +0x284, its ragdoll started (0x10276080(0x35, 0.1))
        p->categorySet(2);
        p->ragdollUsedSet(true);
        p->ragdollCommand(0x35, 0.1f);
    }
}

i32 BehaviourScriptedMove::update(f32 dt, bool abort) {
    // 0x100ADD30: cut on a dispatched hit; a trigger either throughout the move or
    // after reaching the destination and beginning its wait animation.
    if (abort) return kAborted;
    const ScriptPhase* ph = phaseOf(owner_, phaseIndex_);
    if (!ph) return BehaviourMoveAndPlay::update(dt, false);
    const bool hit = ph->cutAnimOnHit && owner_->pafThisFrame();
    if (!ph->checkAtDestination && ph->trigger.hasMethod() && ph->trigger.run() != 0) return kDone;
    if (hit) return kDone;

    const i32 result = BehaviourMoveAndPlay::update(dt, false);  // 0x100AA6B0
    if (result == kRunning && phase_ == 3 && ph->trigger.hasMethod() && ph->trigger.run() != 0) return kDone;
    return result;
}

void BehaviourScriptedMove::exit(bool aborted) {
    // 0x100ADC50
    BehaviourMoveAndPlay::exit(aborted);  // 0x100AA670
    const ScriptPhase* ph = phaseOf(owner_, phaseIndex_);
    if (owner_ && ph && !ph->cutAnimOnHit) owner_->behavioursMutable().maskSet(owner_->behaviours().mask() | 4u);
    if (BaseEnemy_Puppet* p = puppet()) p->steeringMutable().noGravityHoldSet(false);  // vt+0xD4 +0x1B4
}

namespace {
// The target's playable actor (SCR_ObjRefResolve, OBJ_MDFGet class 0x45, its vt+0x12C), null
// when gone or not a player
PlayableActor* playableOf(OBJRef* ref) { return dynamic_cast<PlayableActor*>(entityOfRef(ref)); }
}  // namespace

void BehaviourPrepareAttack::configure(const Entity* target, i32 generic, i32 variant, i32 avoidType, f32 window,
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

void BehaviourPrepareAttack::enter(bool resumed) {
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

bool BehaviourPrepareAttack::inAngle(Gear::Vec3 zombie, Gear::Vec3 target) const {
    // 0x100AAFA0
#pragma clang fp contract(off)
    if (!(std::fabs(target.z - zombie.z) < height_)) return false;
    const Gear::Vec3 s = actor().object->sightGet();  // vt+0x2C
    f32 x = target.x - zombie.x, y = target.y - zombie.y, z = 0.0f;
    if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y)) {
        const f32 k = 1.0f / std::sqrt(y * y + x * x);
        x = k * x;
        y = k * y;
        z = k * 0.0f;
    }

    return std::cos(angle_) <= y * s.y + x * s.x + s.z * z;
}

i32 BehaviourPrepareAttack::update(f32 dt, bool) {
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
        const Gear::Vec3 zp = a.object->posGet();
        const Gear::Vec3 tp = pa->object->posGet();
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
    if (entityOfRef(target_)) {
        EntityCommand c;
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

void BehaviourPrepareAttack::decided(PlayableActor* target) {
    if (id() != 0x3B || result_ != 2) return;  // the punch's 0x10272340 does nothing

    // 0x100AAC50: the miss
    generic_ = variant_ == 1 ? 0x2000007 : 0x2000002;

    // 0x100AAD90: the player's camera shakes by the side the zombie is on (0x100E31B0). Then the
    // target's playable actor (vt+0x12C) queues m_Rumble_GrabNearly (+0xB0C..+0xB24 to
    // 0x102BE6B0, 0x100AACD6)
    if (target) {
        target->grabNearlyShake(actor().object->posGet());
        target->rumbleGrabNearly();
    }

    if (BaseEnemy_Puppet* p = puppet()) p->playGenericAction(generic_, false, false, 0);  // 0x1025BF90
    if (auto* bunny = dynamic_cast<BunnyActor*>(&actor())) bunny->rageMissedGrab();  // 0x10098380
}

void BehaviourPrepareAttack::finish(i32* ret) {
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

void BehaviourPrepareAttack::exit(bool aborted) {
    // 0x100AB170
    BehaviourPathMove::exit(aborted);  // 0x100A78A0
    BaseEnemy_Puppet* p = puppet();
    if (p) p->steeringMutable().sightScaleSet(1.0f);
    if (generic_ != -1 && p) p->stopGenericAction(generic_);  // 0x1025BFE0
    if (PlayableActor* pa = playableOf(target_)) {
        if (p && p->category(4)) return;  // (the target's puppet and its own: a crawler leaves it)
        pa->avoidWindowClose();           // 0x100DF170
    }
}

}  // namespace Rabbids
