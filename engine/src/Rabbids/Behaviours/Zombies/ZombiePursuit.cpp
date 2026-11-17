#include "Rabbids/Behaviours/Zombies/ZombiePursuit.h"

#include <cmath>

#include "Rabbids/Bunnies/BaseEnemy_Puppet.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Math/Vector.h"

// The zombies' pursuit behaviours (the header, ZombiePursuit.h, says what each class does):
//   BehaviourChase          slot 0x1D, update 0x100A0B90: the speed category by the distance to the target
//   BehaviourMoveAndPlay    slot 0x17, 0x100AA4D0..0x100AA870: the path move, then the generic action at the target
//   BehaviourScriptedMove   slot 0x23, 0x100ADA60..0x100ADED0: the scripted phase's stance, move and wait animation
//   BehaviourPrepareAttack  slots 0x3B / 0x4D, 0x100AAFA0..0x100AB990: the lunge, the dodge's decision, the turn
// Was: behaviour_chase.cpp, behaviour_move_and_play.cpp, behaviour_scripted_move.cpp, behaviour_prepare_attack.cpp.
// Docs: docs/gameplay/zombies.md 4.4, 6.3.

namespace Rabbids {

namespace {
// The puppet's speed category (+0x944): 2 runs (the chase inside m_AggressiveRadius, the lunge), 1 is the normal pace
// (the chase beyond m_NormalRadius); [I] the names, from docs/gameplay/zombies.md 4.5 (rage = category 2, runs)
constexpr i32 kSpeedCategoryRun = 2;
constexpr i32 kSpeedCategoryNormal = 1;

// The chase's voice (0x100A0B90): the puppet's own sound list's item 7, played at the first switch to the run
constexpr i32 kChaseVoiceItem = 7;

// vt+0x94(2): the puppet of kind 2, the target actor's third-person puppet (0x100A0B90)
constexpr i32 kThirdPersonPuppetKind = 2;

// The owner's entity type (+0x54 m_type) the versus-play test of the chase's voice asks for (0x100A0B90); [I] what
// the type is isn't traced
constexpr i32 kVersusOwnerType = 0x23;

// The move-and-play's phase (+0x300)
constexpr i32 kPhaseMoving = 1;
constexpr i32 kPhaseArrived = 2;
constexpr i32 kPhasePlaying = 3;

// The puppet's categories the scripted move and the prepare attack ask for (Puppet::category / categorySet)
constexpr i32 kCategoryLyingBody = 2;  // a dead body's stance (0x100ADA60), the ragdoll's category
constexpr i32 kCategoryCrawling = 4;   // crawling (0x10266E60, 0x102720B0(4))

// The scripted move's leg cut (0x102663C0) drawn with the generator: the right leg's when the value is even, else the
// left's (0x100ADA60); [I] what the two values hash isn't traced
constexpr u32 kRightLegCut = 0x863D09FCu;
constexpr u32 kLeftLegCut = 0x060DF401u;

// The scripted move's channel 4 (0x100ADA60 clears it from the actor's behaviours' mask, 0x100ADC50 sets it back),
// unless the phase cuts its animation on a hit
constexpr u32 kScriptedMoveChannel = 4u;

// The scripted move's ragdoll start, 0x10276080(0x35, 0.1): [I] named by use, the command's meaning isn't traced
constexpr i32 kRagdollCommandScripted = 0x35;
constexpr f32 kRagdollCommandValue = 0.1f;

// The prepare attack's dodge types (+0x30C): 1 the distance, 2 the angle, 3 both; 4..7 add the push (the player's
// dodge prompt, 0x100E3130): 4 the push, 5 with the angle, 6 with the distance, 7 with both (0x100AB270)
constexpr i32 kAvoidDistance = 1;
constexpr i32 kAvoidAngle = 2;
constexpr i32 kAvoidDistanceAndAngle = 3;
constexpr i32 kAvoidPush = 4;
constexpr i32 kAvoidPushAndAngle = 5;
constexpr i32 kAvoidPushAndDistance = 6;
constexpr i32 kAvoidPushAngleAndDistance = 7;

// The prepare attack's result (+0x334): 1 connected, 2 avoided
constexpr i32 kResultConnected = 1;
constexpr i32 kResultAvoided = 2;

// The grab's miss, a generic action (0x100AAC50): for the variant 1, else the other
constexpr i32 kGrabMissGenericVariant1 = 0x2000007;
constexpr i32 kGrabMissGeneric = 0x2000002;

// Degrees to radians (the dodge's cone angle, 0x100AB990) and the half circle of the line-of-sight test (0x10097AB0)
constexpr f32 kDegreesToRadians = 0.017453292f;
constexpr f32 kPi = 3.1415927f;

// The smallest component a direction needs to be normalised: the chase's distance (0x100A0B90) and the cone's
// direction (0x100AAFA0)
constexpr f32 kChaseDistanceEpsilon = 0.001f;
constexpr f32 kConeDirectionEpsilon = 0.0001f;
}  // namespace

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
    if (targetPuppet && targetPuppet->puppetOfKind(kThirdPersonPuppetKind)) {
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
    const bool versus = flow && (flow->flags() & GameFlow::kFlagMultiplayer) && owner.type() == kVersusOwnerType;
    if (offScreen && !versus) puppet.playSound(kChaseVoiceItem, puppet.ownSounds(), -1, -1, 0);
}

i32 BehaviourChase::update(f32 dt, bool abort) {
    // 0x100A0B90
#pragma clang fp contract(off)
    const i32 pathResult = BehaviourPathMove::update(dt, abort);
    Entity* target = command_.targetEntity();
    auto* bunny = dynamic_cast<BunnyActor*>(owner_);

    if (bunny && target) bunny->chaseFlagSet(target, complete_);  // 0x10258C20
    BaseEnemy_Puppet* enemyPuppet = puppet();
    if (!enemyPuppet || command_.targetType != 3 || !target || !bunny) return kFailed;

    const Gear::Vec3 zombiePosition = bunny->object->posGet();
    const Gear::Vec3 targetPosition = target->object->posGet();
    const f32 x = targetPosition.x - zombiePosition.x;
    const f32 y = targetPosition.y - zombiePosition.y;
    const f32 z = targetPosition.z - zombiePosition.z;
    f32 distance = 0.0f;

    if (kChaseDistanceEpsilon < std::fabs(x) || kChaseDistanceEpsilon < std::fabs(y) ||
        kChaseDistanceEpsilon < std::fabs(z)) {
        distance = std::sqrt(y * y + x * x + z * z);
    }

    const i32 previousCategory = enemyPuppet->speedCategory();  // +0x944
    speedCategory_ = previousCategory;
    if (distance < bunny->aggressiveRadius())
        speedCategory_ = kSpeedCategoryRun;
    else if (bunny->normalRadius() < distance)
        speedCategory_ = kSpeedCategoryNormal;

    if (speedCategory_ != previousCategory && enemyPuppet->speedCategorySet(speedCategory_))
        chaseVoiceAt(*bunny, *target, *enemyPuppet);

    return pathResult;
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
    phase_ = kPhaseMoving;

    if (soundItem_ != -1) {
        Puppet* ownerPuppet = owner_ ? owner_->puppet() : nullptr;
        if (ownerPuppet) ownerPuppet->playSound(soundItem_, ownerPuppet->ownSounds(), -1, -1, 0);
    }
}

void BehaviourMoveAndPlay::face() {
    // 0x100AA4D0
    if (sight_.x == 0.0f && sight_.y == 0.0f && sight_.z == 0.0f) {
        // A fresh command with the sight and the look of the one it was given (0x10259CA0 twice)
        EntityCommand sightAndLook;
        sightAndLook.sight = command_.sight;
        sightAndLook.look = command_.look;

        EntityCommand command;
        command.merge(sightAndLook);
        owner_->commandSubmit(command);  // 0x1025B880

        return;
    }

    if (BaseEnemy_Puppet* enemyPuppet = puppet()) enemyPuppet->pendingSightSet(sight_);  // +0xD4
}

i32 BehaviourMoveAndPlay::update(f32 dt, bool abort) {
    // 0x100AA6B0
    if (abort) return kAborted;

    i32 result = kRunning;
    if (phase_ == kPhaseMoving) {
        result = BehaviourPathMove::update(dt, false);
        if (result == kDone) {
            phase_ = kPhaseArrived;
            result = kRunning;
        }
    }

    if (phase_ != kPhaseArrived) {
        if (phase_ == kPhasePlaying) {
            BaseEnemy_Puppet* enemyPuppet = puppet();
            if (!enemyPuppet || enemyPuppet->actions().genericDone(generic_)) return kDone;  // 0x1025BEA0

            face();
        }

        return result;
    }

    if (generic_ == -1) return kDone;

    face();
    if (BaseEnemy_Puppet* enemyPuppet = puppet()) {
        enemyPuppet->playGenericAction(generic_, false, false, 0);  // 0x1025BF90
        kitAction_ = enemyPuppet->actions().kitAction();
    }

    phase_ = kPhasePlaying;
    return result;
}

void BehaviourMoveAndPlay::exit(bool aborted) {
    // 0x100AA670
    BehaviourPathMove::exit(aborted);

    if (!keepGeneric_ && generic_ != -1 && phase_ == kPhasePlaying) {
        if (BaseEnemy_Puppet* enemyPuppet = puppet()) enemyPuppet->stopGenericAction(generic_);  // 0x1025BFE0
    }
}

namespace {
// The scripted phase of the actor's table at the index (null when the actor isn't a zombie or the index is past it)
const ScriptPhase* phaseOf(const Actor* actor, u32 index) {
    auto* bunny = dynamic_cast<const BunnyActor*>(actor);
    return bunny && index < bunny->phases().size() ? &bunny->phases()[index] : nullptr;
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
    BaseEnemy_Puppet* enemyPuppet = puppet();
    if (enemyPuppet) {
        enemyPuppet->categorySet(stance_);  // vt+0x120

        // Crawling with no leg missing (0x10266E60): a leg cut off (0x102663C0), drawn with the
        // generator: the right one when its value is even, else the left
        if (enemyPuppet->category(kCategoryCrawling) && !enemyPuppet->effects().legCut()) {
            const u32 randomValue = g_zd_Random.step();
            enemyPuppet->effects().cut(randomValue % 2 != 1 ? kRightLegCut : kLeftLegCut);
        }
    }

    BehaviourMoveAndPlay::enter(resumed);  // 0x100AA610

    const ScriptPhase* scriptPhase = phaseOf(owner_, phaseIndex_);  // (0x10093B80: a copy)
    if (owner_ && scriptPhase && !scriptPhase->cutAnimOnHit)
        owner_->behavioursMutable().maskSet(owner_->behaviours().mask() & ~kScriptedMoveChannel);

    if (enemyPuppet && enemyPuppet->category(kCategoryLyingBody)) {
        // A dead body's stance: the actor's health to 0 (vt+0xE0(0, 0, 1)), its +0x2C4 cleared
        // (0x10254E80), the generic action kept at the exit (+0x31C), the actor's +0xE8A (its time
        // dead waits for the ragdoll, BunnyActor vt+0x184)
        owner_->healthSet(0.0f, false, true);
        keepGeneric_ = true;
        if (auto* bunny = dynamic_cast<BunnyActor*>(owner_)) bunny->deadStanceSet();
    }

    if (ragdoll_ && enemyPuppet) {
        // The puppet in category 2, its +0x284, its ragdoll started (0x10276080(0x35, 0.1))
        enemyPuppet->categorySet(kCategoryLyingBody);
        enemyPuppet->ragdollUsedSet(true);
        enemyPuppet->ragdollCommand(kRagdollCommandScripted, kRagdollCommandValue);
    }
}

i32 BehaviourScriptedMove::update(f32 dt, bool abort) {
    // 0x100ADD30: cut on a dispatched hit; a trigger either throughout the move or
    // after reaching the destination and beginning its wait animation.
    if (abort) return kAborted;

    const ScriptPhase* scriptPhase = phaseOf(owner_, phaseIndex_);
    if (!scriptPhase) return BehaviourMoveAndPlay::update(dt, false);

    const bool hit = scriptPhase->cutAnimOnHit && owner_->pafThisFrame();
    if (!scriptPhase->checkAtDestination && scriptPhase->trigger.hasMethod() && scriptPhase->trigger.run() != 0)
        return kDone;
    if (hit) return kDone;

    const i32 result = BehaviourMoveAndPlay::update(dt, false);  // 0x100AA6B0
    if (result == kRunning && phase_ == kPhasePlaying && scriptPhase->trigger.hasMethod() &&
        scriptPhase->trigger.run() != 0)
        return kDone;

    return result;
}

void BehaviourScriptedMove::exit(bool aborted) {
    // 0x100ADC50
    BehaviourMoveAndPlay::exit(aborted);  // 0x100AA670

    const ScriptPhase* scriptPhase = phaseOf(owner_, phaseIndex_);
    if (owner_ && scriptPhase && !scriptPhase->cutAnimOnHit)
        owner_->behavioursMutable().maskSet(owner_->behaviours().mask() | kScriptedMoveChannel);

    // vt+0xD4 +0x1B4
    if (BaseEnemy_Puppet* enemyPuppet = puppet()) enemyPuppet->steeringMutable().noGravityHoldSet(false);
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
    angle_ = angleDeg * kDegreesToRadians;
    variant_ = variant;
    height_ = height;
    avoidType_ = avoidType;
    window_ = window;
    debug_ = debug;
    qteStart_ = qteStart;
}

void BehaviourPrepareAttack::enter(bool resumed) {
    // 0x100AB0B0
    BaseEnemy_Puppet* enemyPuppet = puppet();

    // 0x1025BDF0 -> 0x10273300: the length of the kit action the generic action gives (0 without a
    // puppet or its map)
    duration_ = enemyPuppet ? enemyPuppet->actionDuration(enemyPuppet->genericLookup(generic_)) : 0.0f;
    rate_ = duration_ / window_;
    if (enemyPuppet) enemyPuppet->speedCategorySet(kSpeedCategoryRun);  // 0x100D01D0

    if (generic_ != -1 && enemyPuppet) {
        enemyPuppet->playGenericAction(generic_, false, false, 0);  // 0x1025BF90
        enemyPuppet->actions().genericSpeedSet(generic_, rate_);    // 0x1025BF30 -> 0x102735F0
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

    const Gear::Vec3 sight = actor().object->sightGet();  // vt+0x2C
    f32 x = target.x - zombie.x;
    f32 y = target.y - zombie.y;
    f32 z = 0.0f;

    if (kConeDirectionEpsilon < std::fabs(x) || kConeDirectionEpsilon < std::fabs(y)) {
        const f32 scale = 1.0f / std::sqrt(y * y + x * x);
        x = scale * x;
        y = scale * y;
        z = scale * 0.0f;
    }

    return std::cos(angle_) <= y * sight.y + x * sight.x + sight.z * z;
}

i32 BehaviourPrepareAttack::update(f32 dt, bool) {
    // 0x100AB270
#pragma clang fp contract(off)
    i32 updateResult = 0;
    timer_ = dt + timer_;
    if (!target_) return kFailed;

    Actor& zombieActor = actor();
    PlayableActor* targetPlayer = playableOf(target_);
    if (!targetPlayer) return kFailed;

    const bool alive = 0.0f < targetPlayer->health();  // +0x1B4
    BaseEnemy_Puppet* enemyPuppet = puppet();

    // (vt+0x94(0): its own puppet) 0x102720B0(4)
    const bool crawling = enemyPuppet && enemyPuppet->category(kCategoryCrawling);

    // The dodge's prompt for the types with the push, once its start is reached
    if (!prompted_ && !crawling &&
        (avoidType_ == kAvoidPush || avoidType_ == kAvoidPushAndAngle || avoidType_ == kAvoidPushAndDistance ||
         avoidType_ == kAvoidPushAngleAndDistance) &&
        qteStart_ <= timer_) {
        targetPlayer->avoidWindowOpen();  // 0x100E3130
        prompted_ = true;
    }

    if (!((timer_ < window_ && alive) || decided_)) {
        const Gear::Vec3 zombiePosition = zombieActor.object->posGet();
        const Gear::Vec3 targetPosition = targetPlayer->object->posGet();
        const f32 dx = zombiePosition.x - targetPosition.x;
        const f32 dy = zombiePosition.y - targetPosition.y;
        const f32 dz = zombiePosition.z - targetPosition.z;
        const bool beyond = distance_ * distance_ <= dy * dy + dx * dx + dz * dz;
        bool avoided = false;
        bool close = false;  // the dodge's window closed (0x100DF170) unless crawling

        switch (avoidType_) {
            case kAvoidDistance:
                avoided = beyond;
                break;
            case kAvoidAngle:
                avoided = !inAngle(zombiePosition, targetPosition);
                break;
            case kAvoidDistanceAndAngle:
                avoided = beyond || !inAngle(zombiePosition, targetPosition);
                break;
            case kAvoidPush:
                avoided = targetPlayer->avoidTake();
                close = true;
                break;  // 0x100AAF50
            case kAvoidPushAndAngle:
                avoided = targetPlayer->avoidTake() || !inAngle(zombiePosition, targetPosition);
                close = true;
                break;
            case kAvoidPushAndDistance:
                avoided = targetPlayer->avoidTake() || beyond;
                close = true;
                break;
            case kAvoidPushAngleAndDistance:
                avoided = targetPlayer->avoidTake() || !inAngle(zombiePosition, targetPosition) || beyond;
                close = true;
                break;
            default:
                break;
        }

        if (close && !crawling) targetPlayer->avoidWindowClose();  // 0x100DF170

        // (0x1006E130: the actor's AI model fetched, nothing done)
        auto* detector = dynamic_cast<ActorDetector*>(&zombieActor);
        const bool seesTarget = detector && detector->lineOfSight(*targetPlayer, kPi);  // 0x10097AB0(π)
        if (!avoided && targetPlayer->attackable(zombieActor.object) && alive && seesTarget)  // 0x100DCF70
            result_ = kResultConnected;
        else
            result_ = kResultAvoided;

        decided(targetPlayer);  // vt+0x38
        decided_ = true;
    }

    if (decided_ && window_ <= timer_) finish(&updateResult);  // vt+0x3C

    // Facing the target: sight and look at it (0x1000CBA0, 0x1025A4E0 twice), submitted (0x1025B880)
    if (entityOfRef(target_)) {
        EntityCommand command;
        command.sight.entity(targetPlayer);
        command.look.entity(targetPlayer);
        zombieActor.commandSubmit(command);
    }

    // The turn's rate: m_PrepareGrab_RotationSpeedCoeffCurve at the timer into the steering's sight
    // scale (+0x218). (MTH_FloatCurveMarkerSet first: the curve editor's marker, not mirrored)
    auto* bunny = dynamic_cast<BunnyActor*>(&zombieActor);
    if (enemyPuppet && bunny && bunny->prepareTurnCurve()) {
        enemyPuppet->steeringMutable().sightScaleSet(
            g_AIFunctionTable->MTH_FloatCurve(bunny->prepareTurnCurve(), timer_));
    }

    // (+0x31C: the debug display of the dodge's cone, 0x100AA9F0: not mirrored)
    return updateResult;
}

void BehaviourPrepareAttack::decided(PlayableActor* target) {
    // the punch's 0x10272340 does nothing
    if (id() != kBehaviourPrepareGrab || result_ != kResultAvoided) return;

    // 0x100AAC50: the miss
    generic_ = variant_ == 1 ? kGrabMissGenericVariant1 : kGrabMissGeneric;

    // 0x100AAD90: the player's camera shakes by the side the zombie is on (0x100E31B0). Then the
    // target's playable actor (vt+0x12C) queues m_Rumble_GrabNearly (+0xB0C..+0xB24 to
    // 0x102BE6B0, 0x100AACD6)
    if (target) {
        target->grabNearlyShake(actor().object->posGet());
        target->rumbleGrabNearly();
    }

    // 0x1025BF90
    if (BaseEnemy_Puppet* enemyPuppet = puppet()) enemyPuppet->playGenericAction(generic_, false, false, 0);
    if (auto* bunny = dynamic_cast<BunnyActor*>(&actor())) bunny->rageMissedGrab();  // 0x10098380
}

void BehaviourPrepareAttack::finish(i32* updateResult) {
    if (id() != kBehaviourPrepareGrab) {
        *updateResult = result_;  // 0x100AAD70
        return;
    }

    // 0x100AAD00
    if (result_ == kResultConnected) {
        *updateResult = kResultConnected;
        return;
    }

    BaseEnemy_Puppet* enemyPuppet = puppet();
    if (!enemyPuppet || enemyPuppet->actions().genericDone(generic_)) {  // 0x1025BEA0
        *updateResult = result_;
        if (auto* bunny = dynamic_cast<BunnyActor*>(&actor())) {
            bunny->idleExtraSet(bunny->prepareGrabCoolDown());                 // +0xE54
            bunny->grabCoolDownOverSet(bunny->prepareGrabCoolDown() <= 0.0f);  // +0xE58
        }
    }
}

void BehaviourPrepareAttack::exit(bool aborted) {
    // 0x100AB170
    BehaviourPathMove::exit(aborted);  // 0x100A78A0

    BaseEnemy_Puppet* enemyPuppet = puppet();
    if (enemyPuppet) enemyPuppet->steeringMutable().sightScaleSet(1.0f);
    if (generic_ != -1 && enemyPuppet) enemyPuppet->stopGenericAction(generic_);  // 0x1025BFE0

    if (PlayableActor* targetPlayer = playableOf(target_)) {
        // (the target's puppet and its own: a crawler leaves it)
        if (enemyPuppet && enemyPuppet->category(kCategoryCrawling)) return;

        targetPlayer->avoidWindowClose();  // 0x100DF170
    }
}

}  // namespace Rabbids
