#include "Rabbids/Behaviours/Zombies/ZombieEnvironmentGrabs.h"

#include "Rabbids/Behaviours/Zombies/ZombieGrabs.h"
#include <algorithm>
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Behaviours/Player/PlayerPaired.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Cheats.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Behaviours/Player/PlayerPosture.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Behaviours/Player/PlayerTraversal.h"
#include "Rabbids/Gameplay/Traversal/MovementAreas.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Puppet/Steering.h"

// ZombieEnvironmentGrabs (source): the crouch-area grab (slot 0x52), the ladder grab (slot 0x5C), their shared pair of
// phases (BehaviourEnvironmentGrab) and the zombie's freeze during the finishing blow (slot 0x59).
//
// Each grab is a phase machine like BehaviourGrab's (ZombieGrabs.cpp), but its pairs aim at a fixed frame (the crouch
// area's matrix, the ladder's last rung) and its actions depend on where the zombie stands. This unit is NOT built with
// -ffp-contract=off (ZombieGrabs.cpp is: the old grab file was split in two for that), so its inlined Gear::dot / length
// / normalize are fused as the DLL's are.
//
// Was: behaviour_environment_grab.cpp, behaviour_finish_him_freeze.cpp.
// Specified by docs/gameplay/zombies.md 4.4 and docs/gameplay/melee.md 6.

namespace Rabbids {

namespace {

// The soft collision's excluded bits while the zombie grabs (vt+0xE0, 0x100130C0): set with 6, cleared at the end
constexpr u32 kGrabSoftColExcluded = 6;

// The paf type of a zombie's grab kill (the same as its punch's, 0x1008001: the infection, docs/gameplay/flow/death.md)
constexpr u32 kGrabKillType = 0x1008001;

// The signal list of the zombie's hit window (the bite's hit, +0x144) and the generic action of feeding on the dead
constexpr i64 kSignalListHit = 1001;
constexpr i32 kFeedAction = 0x20000F;

// The alignment modes of a paired action (BehaviourPairedAction::AlignMode, +0x5C): the partner's reference bone, the
// action's own, a fixed frame (the grabs' `frame_`)
constexpr i32 kAlignPartnerReference = 1;
constexpr i32 kAlignOwnReference = 2;
constexpr i32 kAlignOwnFacing = 5;  // its own, turned to face the partner (the paired action with no partner)
constexpr i32 kAlignFixedFrame = 6;

// The paf types the grabs send: the fall of a middle ladder grab that lets go (as PlayerHit's fall type)
// and the push that throws the zombie back when a crouch-area grab is escaped (the melee push, docs/gameplay/melee.md)
constexpr u32 kPafTypeFall = 0x400000;
constexpr u32 kPafTypePush = 0x8010;
constexpr i32 kWeaponTypePush = 9;

// Crouch-area grab (0x52): the generic actions of its phases (docs/gameplay/zombies.md 4.4). The grab is picked by
// the actors' facing (opposite: facing each other) and, then, the side of the area the zombie stands
constexpr i32 kCrouchGrabSameFacingAction = 0x20001C;
constexpr i32 kCrouchGrabOppositeAction = 0x20001E;
constexpr i32 kCrouchGrabOppositeAlongXAction = 0x20001D;    // [I] the side along the area's x axis
constexpr i32 kCrouchGrabOppositeAgainstXAction = 0x20001F;  // [I] the side against it
constexpr i32 kCrouchStruggleAction = 0x200028;
constexpr i32 kCrouchStruggleOppositeAction = 0x20002B;
constexpr i32 kCrouchBiteAction = 0x20002A;  // the pair that kills; the one before it when the player is spared
constexpr i32 kCrouchBiteOppositeAction = 0x20002D;  // the same, opposite

// Crouch-area grab: the limits of the grab's choice of side
constexpr f32 kSideDeltaEpsilon = 0.0001f;  // the zombie is away from the area's centre beyond this
constexpr f32 kSideDotLimit = 0.4f;  // the area's x axis against the direction to the zombie

// Ladder grab (0x5C): the generic actions of its three pairs, one table each, one entry per kind (top, bottom right,
// bottom left, middle). The third table has the action for a spared player; the killing one's is the next number.
// (the tables are in the functions that use them, named first / second / spared: a table at namespace level
// compiles to other instructions)

// Ladder grab: what the player's climb must have reached before the first pair starts (the puppet's action numbers,
// [I] named by use: 321 is the player stepping off at the top, 310 stepping on at the bottom), the ratios of that
// action's progress and the zombie's distance from the top
constexpr i32 kPlayerLadderTopAction = 321;
constexpr i32 kPlayerLadderBottomAction = 310;
constexpr f32 kTopWaitRatio = 0.7f;
constexpr f32 kTopWaitUntilRatio = 0.95f;
constexpr f32 kTopWaitDistance = 1.5f;
constexpr f32 kBottomWaitRatio = 0.9f;

// Ladder grab (middle): the vertical scale of the actions' root motion, to reach the ladder's foot, stays in this range
constexpr f32 kFallScaleMin = 0.3f;
constexpr f32 kFallScaleMax = 3.0f;

// Finish-him freeze (0x59) helpers. 0x1025BF00: the puppet's 0x102735D0 (the speed when `action` is the wanted one)
void speedSet(Actor* actor, i32 action, f32 speed) {
    if (Puppet* puppet = actor ? actor->puppet() : nullptr) puppet->actions().speedSet(action, speed);
}

i32 currentAction(Actor* actor) {
    const Puppet* puppet = actor ? actor->puppet() : nullptr;
    return puppet ? puppet->actions().action() : -1;  // +0xE8
}

void excludeGrabCollision(Actor& actor, bool grabbing) {
    if (Puppet* puppet = actor.puppet())
        if (sharedLib::SoftCol* soft = puppet->softColGet())
            soft->excludedSet(grabbing ? kGrabSoftColExcluded : 0, grabbing ? 0 : kGrabSoftColExcluded);
}

bool hitImmune(const PlayableActor& player) {
    // 0x101242B0 (m_CheatMode_God or the first-person puppet ignoring pafs) or m_CheatMode_Buddha, as
    // 0x100A3C50, 0x100A4800 and 0x100A4D90 test them
    return cheatSpared(player.puppet());
}

f32 ladderFallScale(const Puppet& puppet, i32 generic, f32 baseZ) {
    // 0x100A54F0 -> 0x10273190: rescale the last MagicBox move to reach the ladder's foot.
    const f32 distance = baseZ - puppet.position().z;
    const i32 action = puppet.genericLookup(generic);
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    MDF* kit = puppet.actions().kit();
    Gear::Vec3 end{};

    if (kit && action >= 0 && ai.ACT_ActionExists(kit, action)) ai.ACT_MBFinalPosGet(kit, action, 0, &end);
    return distance < 0.0f && end.z < 0.0f ? std::clamp(distance / end.z, kFallScaleMin, kFallScaleMax) : 1.0f;
}

}  // namespace

void BehaviourEnvironmentGrab::targetSet(const Entity* target) {
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
}

PlayableActor* BehaviourEnvironmentGrab::player() const {
    Entity* entity = entityOfRef(target_);
    return entity ? dynamic_cast<PlayableActor*>(entity->playableGet()) : nullptr;
}

void BehaviourEnvironmentGrab::pair(PlayableActor& player, i32 generic, i32 reference, i32 zombieAlign, i32 playerAlign,
                                    bool playerDone, f32 zombieScale, f32 playerScale) {
    // 0x100A1920 / 0x100A1970 and 0x100A3360. Both records start on the next managers' update.
    const u32 startUpdate = AIManager::instance()->updates() + 1;

    auto zombieAction = std::make_unique<BehaviourPairedBunny>();
    zombieAction->configure(generic, &player, startUpdate, reference, zombieAlign, true, frame_, zombieScale);
    // The host's remote body has no behaviour manager driving its side of the pair.
    if (id() == kBehaviourCrouchGrab && player.remoteBody()) {
        zombieAction->partnerlessSet(true);
        owner_->startDirect(zombiePair_, std::move(zombieAction));
        CoopLink::grabStepSend(player, static_cast<BunnyActor*>(owner_), generic, playerDone, 0, &frame_);
        return;
    }
    owner_->startDirect(zombiePair_, std::move(zombieAction));

    auto playerAction = std::make_unique<BehaviourPairedPlayer>();
    playerAction->configure(generic, owner_, startUpdate, reference, playerAlign, playerDone, frame_, playerScale);
    player.startDirect(playerPair_, std::move(playerAction));
}

void BehaviourEnvironmentGrab::pairStop(PlayableActor* player, bool releasePlayer) {
    if (!zombiePair_.ended()) zombiePair_.kill(true);
    zombiePair_.release();
    playerPair_.release();

    if (releasePlayer && player && player->alive()) {
        auto empty = std::make_unique<BehaviourPairedPlayer>();
        empty->configure(-1, nullptr, 0, 0, kAlignOwnFacing, true);
        BehaviourHandle droppedHandle;
        player->startDirect(droppedHandle, std::move(empty));
    }
}

void BehaviourEnvironmentGrab::bite(PlayableActor& player) {
    if (bitten_) return;

    auto& zombie = static_cast<BunnyActor&>(*owner_);
    player.healthSet(std::max(0.0f, player.healthOf(false) - zombie.biteDamage()), false, true);
    if (!player.alive()) player.killed(kGrabKillType);

    zombie.idleExtraSet(zombie.repelCoolDown());
    zombie.grabCoolDownOverSet(zombie.repelCoolDown() <= 0.0f);
    bitten_ = true;
}

void BehaviourEnvironmentGrab::feed() {
    auto action = std::make_unique<BehaviourPlayGeneric>();
    action->configure(kFeedAction, false, true, -1);
    owner_->startDirect(zombiePair_, std::move(action));
}

void BehaviourCrouchGrab::enter(bool resumed) {
    phase_ = kPhaseStart;
    spared_ = true;
    bitten_ = opposite_ = struggleStarted_ = false;
    radius_ = -1.0f;
    if (resumed) target_ = nullptr;
    excludeGrabCollision(*owner_, true);

    Puppet* puppet = owner_->puppet();
    MDF* dyn = puppet ? puppet->dyn() : nullptr;
    if (!dyn) return;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    radius_ = ai.DYN_ZDMSizeGet(dyn, 0);
    if (radius_ < 0.0f) return;

    ai.DYN_ZDMLocalPosGet(dyn, 0, &center_);
    const f32 shrunkRadius = 0.8f * radius_;
    const Gear::Vec3 size{shrunkRadius, shrunkRadius, shrunkRadius};

    // 0x100A3810: local_20/local_1C/local_18 form (0, 0, r), keeping the sphere above the feet.
    const Gear::Vec3 origin{0.0f, 0.0f, shrunkRadius};
    ai.DYN_ZDMSizeSet(dyn, 0, &size);
    ai.DYN_ZDMLocalPosSet(dyn, 0, &origin);
}

i32 BehaviourCrouchGrab::update(f32, bool abort) {
    if (abort) return kAborted;

    PlayableActor* target = player();
    if (!target) return kFailed;

    Puppet* zombie = owner_->puppet();
    switch (phase_) {
        case kPhaseStart: {
            CrouchArea* area = CoopLink::grabArea(*target);
            if (!area) return kFailed;

            i32 generic = kCrouchGrabSameFacingAction;
            opposite_ = Gear::dot(target->object->sightGet(), owner_->object->sightGet()) < 0.0f;
            if (opposite_) {
                generic = kCrouchGrabOppositeAction;

                const Gear::Vec3 delta = owner_->object->posGet() - area->object->posGet();
                if (std::abs(delta.x) > kSideDeltaEpsilon || std::abs(delta.y) > kSideDeltaEpsilon ||
                    std::abs(delta.z) > kSideDeltaEpsilon) {
                    const f32 side = Gear::dot(area->object->xAxisGet(), Gear::normalize(delta));
                    if (side > kSideDotLimit) generic = kCrouchGrabOppositeAlongXAction;
                    if (side < -kSideDotLimit) generic = kCrouchGrabOppositeAgainstXAction;
                }
            }

            area->object->matrixGetM44(&frame_);
            pair(*target, generic, 0, kAlignFixedFrame, kAlignFixedFrame, false);
            if (!target->remoteBody()) target->rumbleGrabEnter();
            phase_ = target->remoteBody() ? kPhaseStruggleStart : kPhaseWaitPlayerPair;

            return kRunning;
        }
        case kPhaseWaitPlayerPair: {
            const BehaviourRecord* record = playerPair_.record();
            if (!record || (record->flags & 7u) != BehaviourRecord::kRunning) return kFailed;

            const BehaviourRecord* crouched = target->behaviours().first(kBehaviourCrouched);
            if (!crouched) return kFailed;

            static_cast<BehaviourCrouched&>(*crouched->behaviour).keepWeaponLowered();
            phase_ = kPhaseStruggleStart;

            return kRunning;
        }
        case kPhaseBite:
            if (zombiePair_.ended() || (zombie && zombie->hitSignal())) bite(*target);
            break;
        default:
            break;
    }

    if (!zombiePair_.ended()) return kRunning;
    if (!zombiePair_.succeeded()) return kFailed;

    switch (phase_) {
        case kPhaseStruggleStart:
            pair(*target, opposite_ ? kCrouchStruggleOppositeAction : kCrouchStruggleAction, 0, kAlignFixedFrame,
                 kAlignFixedFrame, false);
            struggleStarted_ = true;  // 0x100A3C50, phase 3, +0x5D
            phase_ = kPhaseOutcome;

            return kRunning;
        case kPhaseOutcome:
            // 0x100A40EB..0x100A411C: +0x5C && +0x5D, independent of the facing flag +0x5F.
            spared_ = (spared_ && struggleStarted_) || hitImmune(*target);
            pair(*target, (opposite_ ? kCrouchBiteOppositeAction : kCrouchBiteAction) - i32(spared_), 0,
                 kAlignFixedFrame, kAlignFixedFrame, spared_);
            if (!spared_)
                if (GameFlow* flow = GameFlow::instance()) flow->deathBookkeeping(1, false);  // 0x100A4217
            phase_ = spared_ ? kPhaseEscaped : kPhaseBite;

            return kRunning;
        case kPhaseEscaped:
            if (zombie) {
                MDF* hit = g_AIFunctionTable->OBJ_MdfByRankGet(zombie->object, 0);
                const Gear::Vec3 position = owner_->object->posGet() + owner_->object->bankingGet();
                pafMessageSend(hit, kPafTypePush, owner_->object->sightGet() * -1.0f, 1.0f, 0.0f, target, position,
                               kWeaponTypePush, 0, 0, DamageInfoBodyPart{}, nullptr);
            }

            return kDone;
        case kPhaseBite:
            if (target->alive()) return kDone;

            feed();
            phase_ = kPhaseFeed;
            return kRunning;
        default:
            return kDone;
    }
}

i32 BehaviourCrouchGrab::stop(i32 reason) {
    PlayableActor* target = player();
    const bool remote = target && target->remoteBody();
    if (remote) CoopLink::grabStepSend(*target, static_cast<BunnyActor*>(owner_), -1, true, 0);
    pairStop(target, !remote && reason != kDone);
    if (target && !spared_) bite(*target);
    excludeGrabCollision(*owner_, false);

    Puppet* puppet = owner_->puppet();
    MDF* dyn = puppet ? puppet->dyn() : nullptr;
    if (dyn && radius_ >= 0.0f) {
        const Gear::Vec3 size{radius_, radius_, radius_};
        g_AIFunctionTable->DYN_ZDMSizeSet(dyn, 0, &size);
        g_AIFunctionTable->DYN_ZDMLocalPosSet(dyn, 0, &center_);
    }

    return reason;
}

void BehaviourLadderGrab::enter(bool resumed) {
    phase_ = kPhaseBegin;
    bitten_ = false;
    spared_ = true;
    fallDamage_ = 0.0f;
    ladder_ = nullptr;
    if (resumed) target_ = nullptr;

    PlayableActor* target = player();
    if (kind_ == kMiddle && target && target->ladder()) {
        fallDamage_ = target->ladderGrabFallDamage(target->ladder()->object->posGet().z);
        spared_ = fallDamage_ < target->healthOf(false) || hitImmune(*target);
        if (!spared_)
            if (GameFlow* flow = GameFlow::instance()) flow->deathBookkeeping(0, true);  // 0x100A4800
    }

    excludeGrabCollision(*owner_, true);
}

i32 BehaviourLadderGrab::begin(PlayableActor& player) {
    const BehaviourRecord* record = player.behaviours().first(kBehaviourLadder);
    Ladder* ladder = player.ladder();
    Puppet* puppet = player.puppet();
    Puppet* zombie = owner_->puppet();

    if (!record || !ladder || !puppet || !zombie) return kFailed;
    if (player.lowering()) return kRunning;

    // The first pair's actions by kind: top, bottom right, bottom left, middle
    constexpr i32 first[] = {0x200032, 0x200036, 0x20004A, 0x200040};
    i32 generic = first[kind_];
    const i32 action = puppet->actions().action();

    if (kind_ == kTop && action == kPlayerLadderTopAction) {
        const f32 ratio = puppet->actions().nodeRatio(-1);
        Gear::Vec3 top = ladder->up().point();
        top.z -= ladder->up().pointHeight();
        if (ratio <= kTopWaitRatio ||
            (ratio < kTopWaitUntilRatio && Gear::length(owner_->object->posGet() - top) > kTopWaitDistance))
            return kRunning;
    }

    if (kind_ == kBottomRight || kind_ == kBottomLeft) {
        if (action == kPlayerLadderBottomAction && puppet->actions().nodeRatio(-1) <= kBottomWaitRatio) return kRunning;

        if (kind_ == kBottomRight &&
            Gear::dot(puppet->object->xAxisGet(), zombie->position() - puppet->position()) < 0.0f)
            generic = first[kBottomLeft];
    }

    // 0x101750D0: the ladder's frame at its last bar.
    ladder->object->matrixGetM44(&frame_);
    const Gear::Vec3 offset =
        ladder->object->bankingGet() * (ladder->barDistance() * f32(ladder->barCount()) + ladder->barOffset());
    frame_.m[12] += offset.x;
    frame_.m[13] += offset.y;
    frame_.m[14] += offset.z;
    static_cast<BehaviourLadder&>(*record->behaviour).grabHandOff();

    // The top aims at the fixed frame with the reference bone 1, the others at the partner's and the player's own bone
    pair(player, generic, kind_ == kTop ? 1 : 0, kind_ == kTop ? kAlignFixedFrame : kAlignPartnerReference,
         kind_ == kTop ? kAlignFixedFrame : kAlignOwnReference, false);
    player.rumbleGrabEnter();
    ladder_ = g_AIFunctionTable->OBJ_ObjRefGet(ladder->object);
    zombie->unColAdd(ladder->object);
    phase_ = kPhaseFirstPair;

    return kRunning;
}

void BehaviourLadderGrab::restorePlayerCollision(PlayableActor& player) {
    if (Puppet* puppet = player.puppet()) {
        puppet->zdmOn(-1);
        if (OBJ* ladder = ladder_ ? g_AIFunctionTable->SCR_ObjRefResolve(ladder_) : nullptr)
            puppet->unColRemove(ladder);
    }
}

void BehaviourLadderGrab::fallHit(PlayableActor& player, f32 damage) {
    if (Puppet* puppet = player.puppet()) {
        MDF* hit = g_AIFunctionTable->OBJ_MdfByRankGet(puppet->object, 0);
        pafMessageSend(hit, kPafTypeFall, {0, 0, 1}, damage, 0.0f, nullptr, player.object->posGet(), -1, 0, 0,
                       DamageInfoBodyPart{}, nullptr);
    }

    fallDamage_ = 0.0f;
}

i32 BehaviourLadderGrab::update(f32, bool abort) {
    if (abort) return kAborted;

    PlayableActor* target = player();
    if (!target) return kFailed;
    if (phase_ == kPhaseBegin) return begin(*target);

    if (!zombiePair_.ended()) {
        if (phase_ == kPhaseSparedPair || phase_ == kPhaseKillingPair) {
            if (playerPair_.ended()) restorePlayerCollision(*target);

            if (Puppet* puppet = target->puppet(); puppet && puppet->signalNow(kSignalListHit)) {
                if (kind_ == kMiddle && fallDamage_ > 0.0f) fallHit(*target, spared_ ? fallDamage_ : 0.0f);
                if (kind_ != kMiddle && !spared_) bite(*target);
            }
        }

        return kRunning;
    }

    if (phase_ == kPhaseKillingPair) bite(*target);
    if (!zombiePair_.succeeded()) return kFailed;

    const bool top = kind_ == kTop;
    switch (phase_) {
        case kPhaseFirstPair: {
            // The second pair's actions by kind
            constexpr i32 second[] = {0x200033, 0x200037, 0x20004B, 0x200041};
            pair(*target, second[kind_], top ? 1 : 0, top ? kAlignFixedFrame : kAlignPartnerReference,
                 top ? kAlignFixedFrame : kAlignOwnReference, false);
            phase_ = kPhaseSecondPair;

            return kRunning;
        }
        case kPhaseSecondPair: {
            spared_ = spared_ || hitImmune(*target);

            // The third pair's actions by kind (the spared player's; the killing pair's is the next number, but not
            // for the top)
            constexpr i32 spared[] = {0x200034, 0x200038, 0x20004C, 0x200042};
            const i32 generic = spared[kind_] + (!top && !spared_ ? 1 : 0);
            f32 zombieScale = 1.0f, playerScale = 1.0f;

            if (kind_ == kMiddle && ladder_) {
                if (OBJ* ladder = g_AIFunctionTable->SCR_ObjRefResolve(ladder_)) {
                    const f32 baseZ = ladder->posGet().z;
                    if (Puppet* zombie = owner_->puppet()) zombieScale = ladderFallScale(*zombie, generic, baseZ);
                    if (Puppet* puppet = target->puppet()) playerScale = ladderFallScale(*puppet, generic, baseZ);
                }
            }

            pair(*target, generic, top ? 1 : 0, top ? kAlignFixedFrame : kAlignPartnerReference,
                 top ? kAlignFixedFrame : kAlignOwnReference, spared_, zombieScale, playerScale);
            if (!spared_)
                if (GameFlow* flow = GameFlow::instance()) flow->deathBookkeeping(0, true);  // 0x100A4D90
            phase_ = spared_ ? kPhaseSparedPair : kPhaseKillingPair;

            return kRunning;
        }
        case kPhaseSparedPair:
            if (kind_ == kMiddle && fallDamage_ > 0.0f) fallHit(*target, fallDamage_);
            return kDone;
        case kPhaseKillingPair:
            if (target->alive()) return kDone;

            feed();
            phase_ = kPhaseFeed;
            return kRunning;
        default:
            return kDone;
    }
}

void BehaviourLadderGrab::exit(bool aborted) {
    PlayableActor* target = player();
    if (target) {
        restorePlayerCollision(*target);
        if (!spared_) bite(*target);
    }

    pairStop(target, aborted);
    if (Puppet* zombie = owner_->puppet())
        if (OBJ* ladder = ladder_ ? g_AIFunctionTable->SCR_ObjRefResolve(ladder_) : nullptr)
            zombie->unColRemove(ladder);
    excludeGrabCollision(*owner_, false);
}

void BehaviourFinishHimFreeze::enter(bool) {
    // 0x100916B0
    time_ = 0.0f;
    duration_ = kSlowDownTime;

    const Puppet* puppet = owner_ ? owner_->puppet() : nullptr;
    const f32 speed = puppet ? puppet->actions().speed() : 1.0f;  // 0x1025BD40
    speed_ = 0.0f <= speed - kStoppedSpeed ? speed : kStoppedSpeed;
}

i32 BehaviourFinishHimFreeze::update(f32 dt, bool abort) {
    // 0x100919D0
    const i32 action = currentAction(owner_);
    f32 progress = time_ / duration_;
    if (1.0f - progress < 0.0f) progress = 1.0f;

    speedSet(owner_, action, (kStoppedSpeed - speed_) * progress + speed_);
    const i32 result = abort ? kAborted : kRunning;
    time_ = time_ + dt;

    return result;
}

void BehaviourFinishHimFreeze::exit(bool) {
    // 0x10091760
    speedSet(owner_, currentAction(owner_), speed_);
}

}  // namespace Rabbids
