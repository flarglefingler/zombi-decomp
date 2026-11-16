#include "Rabbids/Behaviours/Zombies/ZombieEnvironmentGrabs.h"

#include "Rabbids/Behaviours/Zombies/ZombieGrabs.h"
#include <algorithm>
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Zombies/EnemyManager.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Behaviours/Player/PlayerPaired.h"
#include "Rabbids/Behaviours/Zombies/ZombieActions.h"
#include "Rabbids/Behaviours/Behaviour.h"
#include "Rabbids/Zombies/BunnyActor/BunnyActor.h"
#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Flow/cheat_gate.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Entity/EntityCommand.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/score_manager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/Behaviours/Player/PlayerPosture.h"
#include "Rabbids/Behaviours/Player/PlayerTraversal.h"
#include "Rabbids/Gameplay/Traversal/crouch_area.h"
#include "Rabbids/Gameplay/Traversal/ladder.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Puppet/Steering.h"

// ZombieEnvironmentGrabs (source): the crouch-area and ladder grabs and the finishing blow's freeze.

namespace Rabbids {

namespace {

void excludeGrabCollision(Actor& actor, bool grabbing) {
    if (Puppet* puppet = actor.puppet())
        if (sharedLib::SoftCol* soft = puppet->softColGet()) soft->excludedSet(grabbing ? 6 : 0, grabbing ? 0 : 6);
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
    return distance < 0.0f && end.z < 0.0f ? std::clamp(distance / end.z, 0.3f, 3.0f) : 1.0f;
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
    const u32 start = AIManager::instance()->updates() + 1;
    auto zombieAction = std::make_unique<BehaviourPairedBunny>();
    zombieAction->configure(generic, &player, start, reference, zombieAlign, true, frame_, zombieScale);
    owner_->startDirect(zombiePair_, std::move(zombieAction));
    auto playerAction = std::make_unique<BehaviourPairedPlayer>();
    playerAction->configure(generic, owner_, start, reference, playerAlign, playerDone, frame_, playerScale);
    player.startDirect(playerPair_, std::move(playerAction));
}

void BehaviourEnvironmentGrab::pairStop(PlayableActor* player, bool releasePlayer) {
    if (!zombiePair_.ended()) zombiePair_.kill(true);
    zombiePair_.release();
    playerPair_.release();
    if (releasePlayer && player && player->alive()) {
        auto empty = std::make_unique<BehaviourPairedPlayer>();
        empty->configure(-1, nullptr, 0, 0, 5, true);
        BehaviourHandle handle;
        player->startDirect(handle, std::move(empty));
    }
}

void BehaviourEnvironmentGrab::bite(PlayableActor& player) {
    if (bitten_) return;
    auto& zombie = static_cast<BunnyActor&>(*owner_);
    player.healthSet(std::max(0.0f, player.healthOf(false) - zombie.biteDamage()), false, true);
    if (!player.alive()) player.killed(0x1008001);
    zombie.idleExtraSet(zombie.repelCoolDown());
    zombie.grabCoolDownOverSet(zombie.repelCoolDown() <= 0.0f);
    bitten_ = true;
}

void BehaviourEnvironmentGrab::feed() {
    auto action = std::make_unique<BehaviourPlayGeneric>();
    action->configure(0x20000F, false, true, -1);
    owner_->startDirect(zombiePair_, std::move(action));
}

void BehaviourCrouchGrab::enter(bool resumed) {
    phase_ = 1;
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
    const f32 r = 0.8f * radius_;
    const Gear::Vec3 size{r, r, r};

    // 0x100A3810: local_20/local_1C/local_18 form (0, 0, r), keeping the sphere above the feet.
    const Gear::Vec3 origin{0.0f, 0.0f, r};
    ai.DYN_ZDMSizeSet(dyn, 0, &size);
    ai.DYN_ZDMLocalPosSet(dyn, 0, &origin);
}

i32 BehaviourCrouchGrab::update(f32, bool abort) {
    if (abort) return kAborted;
    PlayableActor* target = player();
    if (!target) return kFailed;
    Puppet* zombie = owner_->puppet();
    switch (phase_) {
        case 1: {
            CrouchArea* area = target->crouchAreaIn();
            if (!area) return kFailed;
            i32 generic = 0x20001C;
            opposite_ = Gear::dot(target->object->sightGet(), owner_->object->sightGet()) < 0.0f;
            if (opposite_) {
                generic = 0x20001E;
                const Gear::Vec3 delta = owner_->object->posGet() - area->object->posGet();
                if (std::abs(delta.x) > 0.0001f || std::abs(delta.y) > 0.0001f || std::abs(delta.z) > 0.0001f) {
                    const f32 side = Gear::dot(area->object->xAxisGet(), Gear::normalize(delta));
                    if (side > 0.4f) generic = 0x20001D;
                    if (side < -0.4f) generic = 0x20001F;
                }
            }

            area->object->matrixGetM44(&frame_);
            pair(*target, generic, 0, 6, 6, false);
            target->rumbleGrabEnter();
            phase_ = 2;

            return kRunning;
        }
        case 2: {
            const BehaviourRecord* record = playerPair_.record();
            if (!record || (record->flags & 7u) != BehaviourRecord::kRunning) return kFailed;
            const BehaviourRecord* crouched = target->behaviours().first(0x46);
            if (!crouched) return kFailed;
            static_cast<BehaviourCrouched&>(*crouched->behaviour).keepWeaponLowered();
            phase_ = 3;

            return kRunning;
        }
        case 6:
            if (zombiePair_.ended() || (zombie && zombie->hitSignal())) bite(*target);
            break;
        default:
            break;
    }

    if (!zombiePair_.ended()) return kRunning;
    if (!zombiePair_.succeeded()) return kFailed;
    switch (phase_) {
        case 3:
            pair(*target, opposite_ ? 0x20002B : 0x200028, 0, 6, 6, false);
            struggleStarted_ = true;  // 0x100A3C50, phase 3, +0x5D
            phase_ = 4;
            return kRunning;
        case 4:
            // 0x100A40EB..0x100A411C: +0x5C && +0x5D, independent of the facing flag +0x5F.
            spared_ = (spared_ && struggleStarted_) || hitImmune(*target);
            pair(*target, (opposite_ ? 0x20002D : 0x20002A) - i32(spared_), 0, 6, 6, spared_);
            if (!spared_)
                if (GameFlow* flow = GameFlow::instance()) flow->deathBookkeeping(1, false);  // 0x100A4217
            phase_ = spared_ ? 5 : 6;

            return kRunning;
        case 5:
            if (zombie) {
                MDF* hit = g_AIFunctionTable->OBJ_MdfByRankGet(zombie->object, 0);
                const Gear::Vec3 pos = owner_->object->posGet() + owner_->object->bankingGet();
                pafMessageSend(hit, 0x8010, owner_->object->sightGet() * -1.0f, 1.0f, 0.0f, target, pos, 9, 0, 0,
                               DamageInfoBodyPart{}, nullptr);
            }

            return kDone;
        case 6:
            if (target->alive()) return kDone;
            feed();
            phase_ = 7;
            return kRunning;
        default:
            return kDone;
    }
}

i32 BehaviourCrouchGrab::stop(i32 reason) {
    PlayableActor* target = player();
    pairStop(target, reason != kDone);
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
    phase_ = 1;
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
    const BehaviourRecord* record = player.behaviours().first(0x44);
    Ladder* ladder = player.ladder();
    Puppet* puppet = player.puppet();
    Puppet* zombie = owner_->puppet();

    if (!record || !ladder || !puppet || !zombie) return kFailed;
    if (player.lowering()) return kRunning;

    constexpr i32 first[] = {0x200032, 0x200036, 0x20004A, 0x200040};
    i32 generic = first[kind_];
    const i32 action = puppet->actions().action();

    if (kind_ == kTop && action == 321) {
        const f32 ratio = puppet->actions().nodeRatio(-1);
        Gear::Vec3 top = ladder->up().point();
        top.z -= ladder->up().pointHeight();
        if (ratio <= 0.7f || (ratio < 0.95f && Gear::length(owner_->object->posGet() - top) > 1.5f)) return kRunning;
    }

    if (kind_ == kBottomRight || kind_ == kBottomLeft) {
        if (action == 310 && puppet->actions().nodeRatio(-1) <= 0.9f) return kRunning;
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
    pair(player, generic, kind_ == kTop ? 1 : 0, kind_ == kTop ? 6 : 1, kind_ == kTop ? 6 : 2, false);
    player.rumbleGrabEnter();
    ladder_ = g_AIFunctionTable->OBJ_ObjRefGet(ladder->object);
    zombie->unColAdd(ladder->object);
    phase_ = 2;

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
        pafMessageSend(hit, 0x400000, {0, 0, 1}, damage, 0.0f, nullptr, player.object->posGet(), -1, 0, 0,
                       DamageInfoBodyPart{}, nullptr);
    }

    fallDamage_ = 0.0f;
}

i32 BehaviourLadderGrab::update(f32, bool abort) {
    if (abort) return kAborted;
    PlayableActor* target = player();
    if (!target) return kFailed;
    if (phase_ == 1) return begin(*target);

    if (!zombiePair_.ended()) {
        if (phase_ == 4 || phase_ == 5) {
            if (playerPair_.ended()) restorePlayerCollision(*target);
            if (Puppet* puppet = target->puppet(); puppet && puppet->signalNow(1001)) {
                if (kind_ == kMiddle && fallDamage_ > 0.0f) fallHit(*target, spared_ ? fallDamage_ : 0.0f);
                if (kind_ != kMiddle && !spared_) bite(*target);
            }
        }

        return kRunning;
    }

    if (phase_ == 5) bite(*target);
    if (!zombiePair_.succeeded()) return kFailed;
    const bool top = kind_ == kTop;
    switch (phase_) {
        case 2: {
            constexpr i32 second[] = {0x200033, 0x200037, 0x20004B, 0x200041};
            pair(*target, second[kind_], top ? 1 : 0, top ? 6 : 1, top ? 6 : 2, false);
            phase_ = 3;
            return kRunning;
        }
        case 3: {
            spared_ = spared_ || hitImmune(*target);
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

            pair(*target, generic, top ? 1 : 0, top ? 6 : 1, top ? 6 : 2, spared_, zombieScale, playerScale);
            if (!spared_)
                if (GameFlow* flow = GameFlow::instance()) flow->deathBookkeeping(0, true);  // 0x100A4D90
            phase_ = spared_ ? 4 : 5;

            return kRunning;
        }
        case 4:
            if (kind_ == kMiddle && fallDamage_ > 0.0f) fallHit(*target, fallDamage_);
            return kDone;
        case 5:
            if (target->alive()) return kDone;
            feed();
            phase_ = 6;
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

namespace {
// 0x1025BF00: the puppet's 0x102735D0 (the speed when `action` is the wanted one)
void speedSet(Actor* a, i32 action, f32 speed) {
    if (Puppet* p = a ? a->puppet() : nullptr) p->actions().speedSet(action, speed);
}

i32 currentAction(Actor* a) {
    const Puppet* p = a ? a->puppet() : nullptr;
    return p ? p->actions().action() : -1;  // +0xE8
}
}  // namespace

void BehaviourFinishHimFreeze::enter(bool) {
    // 0x100916B0
    time_ = 0.0f;
    duration_ = 0.1f;
    const Puppet* p = owner_ ? owner_->puppet() : nullptr;
    const f32 speed = p ? p->actions().speed() : 1.0f;  // 0x1025BD40
    speed_ = 0.0f <= speed - 0.01f ? speed : 0.01f;
}

i32 BehaviourFinishHimFreeze::update(f32 dt, bool abort) {
    // 0x100919D0
    const i32 action = currentAction(owner_);
    f32 r = time_ / duration_;
    if (1.0f - r < 0.0f) r = 1.0f;
    speedSet(owner_, action, (0.01f - speed_) * r + speed_);
    const i32 result = abort ? kAborted : kRunning;
    time_ = time_ + dt;

    return result;
}

void BehaviourFinishHimFreeze::exit(bool) {
    // 0x10091760
    speedSet(owner_, currentAction(owner_), speed_);
}

}  // namespace Rabbids
