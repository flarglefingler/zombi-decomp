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
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/SoftCol.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Behaviours/Player/PlayerPosture.h"
#include "Rabbids/Behaviours/Player/PlayerTraversal.h"
#include "Rabbids/Gameplay/Traversal/MovementAreas.h"
#include "Rabbids/Weapons/DamageInfo.h"
#include "Rabbids/Entity/Actor.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Rabbids/Puppet/Steering.h"

// ZombieGrabs (source): the zombie's grab-bite (slot 0x39) and its paired action (slot 0x3D).
//
// BehaviourGrab runs a grab as phases (grab, struggle, bite, feeding): each phase starts a paired action on the zombie
// (BehaviourPairedBunny here) and one on the player (PlayerPaired.h), both on the same update of the managers, and
// waits for the zombie's to end.// This unit is built with -ffp-contract=off (CMake's list); the crouch-area and ladder grabs that share the pair are in
// ZombieEnvironmentGrabs.cpp, which is not (the old grab file was split in two for that).
//
// Was: behaviour_grab.cpp, behaviour_paired_bunny.cpp (the flagged half of the old grab files).
// Specified by docs/gameplay/zombies.md 4.4 and docs/player.md, Behaviours.

namespace Rabbids {

namespace {

// The auto-injector's item (the struggle's counter spends one) and the actions the player presses to counter
constexpr i32 kAutoInjector = 0x1FB;
constexpr u32 kCounterWithInjector = 4;
constexpr u32 kCounterCrawler = 0x16;

// The struggle's prompt (0x100A20A0): menu file 5, the rank of the line for the injector and for a crawler
constexpr i32 kStruggleTextFile = 5;
constexpr i32 kStruggleTextInjector = 0x9B;
constexpr i32 kStruggleTextCrawler = 0x9C;

// The puppet category of a crawler (0x102720B0(4)) and the soft collision's excluded bits while the zombie grabs (vt+0xE0,
// 0x100130C0: set with 6, cleared at the end)
constexpr i32 kCrawlerCategory = 4;
constexpr u32 kGrabSoftColExcluded = 6;

// The paf type of a zombie's grab kill (the same as its punch's, 0x1008001: the infection, docs/gameplay/flow/death.md)
constexpr u32 kGrabKillType = 0x1008001;

// The zombie puppet's signal list that puts the player's weapon away at once (list 1012, 0x100A20A0)
constexpr i64 kSignalListWeaponAway = 0x3F4;

// The alignment modes of a paired action's two sides (BehaviourPairedAction::AlignMode, +0x5C): the zombie's onto the
// partner's reference bone, the player's its own turned to face the partner
constexpr i32 kAlignPartnerFaced = 4;
constexpr i32 kAlignOwnFacing = 5;

// The generic actions of the grab's phases (docs/gameplay/zombies.md 4.4): both sides play the same one unless the
// comment says otherwise. A crawler is a zombie whose puppet is in category 4; "deep water" is the zombie in deep water.
//
// Phase 1, the grab (aiming: the player aims its weapon; crouch area: the player is in a crouch area)
constexpr i32 kGrabAction = 0x200001;
constexpr i32 kGrabAimingAction = 0x200009;
constexpr i32 kGrabCrawlerAction = 0x200005;
constexpr i32 kGrabCrawlerAimingAction = 0x20000A;
constexpr i32 kGrabCrouchAreaAction = 0x200022;

// Phase 2, the struggle (the zombie's side is always the first of its pair; the player's side takes the counter's
// action when the player has a way to counter: an injector, or a crawler's grab)
constexpr i32 kStruggleAction = 0x200018;
constexpr i32 kStrugglePlayerCounterAction = 0x200044;
constexpr i32 kStruggleCrawlerAction = 0x200019;
constexpr i32 kStruggleCrawlerDeepWaterAction = 0x200046;
constexpr i32 kStruggleCrouchAreaAction = 0x200023;
constexpr i32 kStruggleCrouchAreaPlayerCounterAction = 0x200045;

// Phase 3, no press in time: the grab holds on and the bite follows ([I] named by use)
constexpr i32 kStruggleLostAction = 0x200016;
constexpr i32 kStruggleLostCrawlerAction = 0x200017;
constexpr i32 kStruggleLostCrawlerDeepWaterAction = 0x200048;
constexpr i32 kStruggleLostCrouchAreaAction = 0x200025;

// Phase 3, the press came in time: the zombie is thrown off and killed (docs/gameplay/zombies.md 4.4)
constexpr i32 kThrowOffAction = 0x200014;
constexpr i32 kThrowOffCrawlerAction = 0x200015;
constexpr i32 kThrowOffCrawlerDeepWaterAction = 0x200047;
constexpr i32 kThrowOffCrouchAreaAction = 0x200024;

// Phase 4, the bite (spared: the bite that doesn't kill, with the cheats on; lethal: the one that kills)
constexpr i32 kBiteSparedAction = 0x20000B;
constexpr i32 kBiteLethalAction = 0x20000C;
constexpr i32 kBiteJammerLethalAction = 0x20001B;
constexpr i32 kBiteCrawlerSparedAction = 0x20000D;
constexpr i32 kBiteCrawlerLethalAction = 0x20000E;
constexpr i32 kBiteCrawlerDeepWaterLethalAction = 0x200049;
constexpr i32 kBiteCrouchAreaLethalAction = 0x200026;
constexpr i32 kBiteCrouchAreaSparedAction = 0x200024;

// Phase 6, the zombie feeds on the dead player (the generic action of behaviour 0x3E)
constexpr i32 kFeedAction = 0x20000F;
constexpr i32 kFeedCrouchAreaAction = 0x200027;

void syringeHold(PlayableActor& actor, bool hold) {
    if (auto* puppet = instanceOf<HumanPuppetFPS>(actor.puppetContextObject(0))) puppet->syringeHoldSet(hold);
}

AppInventory* grabInventory() {
    const DRCManager* manager = DRCManager::instance();
    return manager ? manager->inventory() : nullptr;
}

// The managers' update count + 1 (DAT_1038D7B4 +0x34): both sides of a phase start on the next one
u32 nextUpdate() {
    const AIManager* manager = AIManager::instance();
    return (manager ? manager->updates() : 0) + 1u;
}

// 0x101242B0 (m_CheatMode_God, or player 0's first-person puppet ignoring pafs, 0x10273FC0) or
// m_CheatMode_Buddha (+0x106C): the bite isn't lethal then
bool spared(const PlayableActor& playable) { return cheatSpared(playable.puppet()); }

}  // namespace

void BehaviourGrab::configure(const Entity* target) {
    // 0x100AE6F0
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
}

void BehaviourGrab::pair(Actor& on, bool zombieSide, Actor& partner, i32 generic, u32 startUpdate, i32 alignMode,
                         bool done, BehaviourHandle* handleToKeep, bool partnerless) {
    std::unique_ptr<Behaviour> behaviour = on.behaviourTable().create(kBehaviourPairedAction);  // 0x1025D300
    if (!behaviour) {
        if (zombieSide)
            behaviour = std::make_unique<BehaviourPairedBunny>();
        else
            behaviour = std::make_unique<BehaviourPairedPlayer>();
    }

    if (auto* pairedAction = dynamic_cast<BehaviourPairedAction*>(behaviour.get())) {
        pairedAction->configure(generic, &partner, startUpdate, 0, alignMode, done);
        pairedAction->partnerlessSet(partnerless);
    }

    BehaviourHandle droppedHandle;
    on.startDirect(handleToKeep ? *handleToKeep : droppedHandle,
                   std::move(behaviour));  // 0x10253F60 (0x100942F0 into +0x10)
}

void BehaviourGrab::enter(bool resumed) {
    // 0x100A1BD0
    paired_.release();
    phase_ = kPhaseStart;
    bitten_ = thrownOff_ = false;
    crouchArea_ = false;  // (+0x1E with it)
    prompt_ = false;

    auto* player = dynamic_cast<Actor*>(entityOfRef(target_));  // OBJ_MDFGet(0x45) -> vt+0x2C
    PlayableActor* playable = player ? dynamic_cast<PlayableActor*>(player->playableGet()) : nullptr;  // vt+0x12C
    if (playable) {
        if (playable->inCrouchArea()) crouchArea_ = true;  // vt+0x134
        syringeHold(*playable, true);                      // 0x100A1CC7 -> 0x100724C0(1)
    }

    auto* bunny = dynamic_cast<BunnyActor*>(owner_);
    Puppet* zombiePuppet = owner_->puppet();                           // (+0xBC, vt+0x94(0))
    const bool crawling = zombiePuppet && zombiePuppet->category(kCrawlerCategory);  // 0x102720B0(4)

    // 0x100A1BD0: the crawler has a counter without the injector outside a crouch area.
    // Other non-jammer grabs allow a counter when the inventory has a dose.
    const AppInventory* inventory = grabInventory();
    const bool hasDose = inventory && inventory->countOf(kAutoInjector) > 0;
    struggle_ = !(bunny && bunny->jammer()) && ((!crouchArea_ && crawling) || hasDose);
    lethal_ = !(playable && spared(*playable));
    bites_ = false;

    // A guest owns its doses. Only the host decides whether the counter succeeded.
    remote_ = playable && playable->player() && playable->player()->remote;
    if (remote_) {
        struggle_ = !(bunny && bunny->jammer()) &&
                    ((!crouchArea_ && crawling) || CoopLink::remoteHasDose(playable->player()->index));
        lethal_ = true;
        bites_ = !struggle_;
    } else if (!struggle_) {
        bites_ = true;
        if (GameFlow* flow = GameFlow::instance(); lethal_ && flow)
            flow->deathBookkeeping(0, true);  // 0x100A1BD0 -> 0x101A03E0(0, 1)
    }

    if (zombiePuppet)
        if (sharedLib::SoftCol* softCol = zombiePuppet->softColGet())
            softCol->excludedSet(kGrabSoftColExcluded, 0);  // vt+0xE0, 0x100130C0(6, 0)

    if (resumed) target_ = nullptr;  // (a resumed grab has no target: it fails)

    // (+0xC98..+0xCA4, an online content id of the zombie: the rendezvous user content store's
    // vt+0x10 (0x102CD020); not mirrored, there's no online play)
}

i32 BehaviourGrab::update(f32, bool abort) {
    // 0x100A20A0. Left whole, a switch over the phases: cut into one step per phase, the compiler inlines the player
    // manager's held() / changed() and grabInventory() into the steps and the unit no longer holds their out-of-line
    // copies (cleanup_tucheck.py reports them DISAPPEARED), so the cut was undone.
    if (abort) return kAborted;

    auto* player = dynamic_cast<Actor*>(entityOfRef(target_));
    if (!player) return kFailed;

    auto* playable = dynamic_cast<PlayableActor*>(player->playableGet());
    if (!playable) return kFailed;

    if (CoopLink::active() && owner_->health() <= 0.0f && !bitten_) return kAborted;
    if (remote_) return updateRemote(*player);

    Actor& zombie = *owner_;
    auto* bunny = dynamic_cast<BunnyActor*>(owner_);
    Puppet* zombiePuppet = owner_->puppet();
    const bool crawling = zombiePuppet && zombiePuppet->category(kCrawlerCategory);
    const bool zombieDeep = zombiePuppet && zombiePuppet->inDeepWater();  // 0x10273F60

    switch (phase_) {
        case kPhaseStart: {
            // Once the player's weapon is down, the grab pair starts on both sides
            if (!playable->loweredOrNone()) return kRunning;  // 0x100E6D30

            const u32 startUpdate = nextUpdate();
            if (!crouchArea_) {
                pair(zombie, true, *player, kGrabAction, startUpdate, kAlignPartnerFaced, true, &paired_);

                // (the game flags' bit 12, the multiplayer's keyboard: PA +0x101C / +0x1020 = 0.5;
                // [I] clear)
                if (!playable->aiming()) {  // vt+0x1CC
                    pair(*player, false, zombie, crawling ? kGrabCrawlerAction : kGrabAction, startUpdate,
                         kAlignOwnFacing, false, nullptr);
                } else {
                    pair(*player, false, zombie, crawling ? kGrabCrawlerAimingAction : kGrabAimingAction, startUpdate,
                         kAlignOwnFacing, false, nullptr);
                }

                // a crawler always struggles, the others when they can be countered (never a jammer)
                phase_ = (crawling || (struggle_ && !(bunny && bunny->jammer()))) ? kPhaseGrab : kPhaseBiteLeadIn;
            } else {
                pair(zombie, true, *player, kGrabCrouchAreaAction, startUpdate, kAlignPartnerFaced, true, &paired_);
                pair(*player, false, zombie, kGrabCrouchAreaAction, startUpdate, kAlignOwnFacing, false, nullptr);
                phase_ = kPhaseGrab;
            }

            // The target's playable actor (vt+0x12C) queues m_Rumble_GrabEnter (0x100A23E5 ->
            // 0x100A3300: +0xAF0..+0xB08 to 0x102BE6B0), after the phase
            playable->rumbleGrabEnter();
            return kRunning;
        }
        case kPhaseGrab: {
            // When the grab pair has ended well, the struggle pair starts (and the counter's prompt)
            if (!paired_.ended()) return kRunning;     // 0x100A14D0
            if (!paired_.succeeded()) return kFailed;  // 0x100A1460

            const u32 startUpdate = nextUpdate();
            if (!crouchArea_) {
                pair(zombie, true, *player, kStruggleAction, startUpdate, kAlignPartnerFaced, true, &paired_);

                i32 playerAction;
                if (!crawling)
                    playerAction = struggle_ ? kStrugglePlayerCounterAction : kStruggleAction;
                else
                    playerAction = zombieDeep ? kStruggleCrawlerDeepWaterAction : kStruggleCrawlerAction;

                pair(*player, false, zombie, playerAction, startUpdate, kAlignOwnFacing, false, nullptr);
            } else {
                pair(zombie, true, *player, kStruggleCrouchAreaAction, startUpdate, kAlignPartnerFaced, true, &paired_);
                pair(*player, false, zombie,
                     struggle_ ? kStruggleCrouchAreaPlayerCounterAction : kStruggleCrouchAreaAction, startUpdate,
                     kAlignOwnFacing, false, nullptr);
            }

            if (struggle_) {
                // 0x100A20A0: menu file 5, ranks 0x9B (injector) and 0x9C (crawler).
                const PlayerManager* controller = playable->player() ? playable->player()->controller : nullptr;
                if (Hud* hud = gameHud()) {
                    StringStruct message;
                    const PlayerManager* players = PlayerManager::instance();
                    message.owner = players ? players->localizationMenuBank() : 0;
                    message.txtRank = kStruggleTextFile;
                    message.txdRank = crawling ? kStruggleTextCrawler : kStruggleTextInjector;

                    const u32 action = !crouchArea_ && crawling ? kCounterCrawler : kCounterWithInjector;
                    const i32 icon = controller ? Hud::icon(controller->inputType(), action, 0) : 1;
                    hud->activeTextSet(true, message.text(), icon);
                    prompt_ = true;
                }
            }

            phase_ = kPhaseStruggle;
            thrownOff_ = false;
            return kRunning;
        }
        case kPhaseStruggle: {
            // The counter's press is read while the struggle pair runs; when it has ended well, the bite's lead-in
            // starts, or, when the press came in time, the zombie is thrown off
            if (struggle_ && !thrownOff_) {
                // 0x100A2600–0x100A2842: the action in gameplay set 0, down and changed.
                // The separate +0x2D20 input (0.5 <= it, 0x100A2842) is the GamePad's motion read, skipped on PC (0x101989F0:
                // io::Interface vt+0x18 = 0xBA0A00 returns -1): it is 0, so nothing is added here.
                const PlayerManager* controller = playable->player() ? playable->player()->controller : nullptr;
                const u32 action = !crouchArea_ && crawling ? kCounterCrawler : kCounterWithInjector;
                thrownOff_ = controller && controller->held(action) && controller->changed(action);
                if (thrownOff_ && prompt_) {
                    if (Hud* hud = gameHud()) hud->activeTextSet(false, "", -1);
                    prompt_ = false;
                }
            }

            if (!paired_.ended()) return kRunning;

            if (Hud* hud = gameHud()) hud->activeTextSet(false, "", -1);  // 0x1012E530(0, "", −1)
            prompt_ = false;
            if (!paired_.succeeded()) return kFailed;

            const u32 startUpdate = nextUpdate();
            if (!(struggle_ && thrownOff_)) {
                if (!crouchArea_) {
                    pair(zombie, true, *player, kStruggleLostAction, startUpdate, kAlignPartnerFaced, true, &paired_);

                    i32 playerAction = kStruggleLostAction;
                    if (crawling)
                        playerAction = zombieDeep ? kStruggleLostCrawlerDeepWaterAction : kStruggleLostCrawlerAction;
                    pair(*player, false, zombie, playerAction, startUpdate, kAlignPartnerFaced, false, nullptr);
                } else {
                    pair(zombie, true, *player, kStruggleLostCrouchAreaAction, startUpdate, kAlignPartnerFaced, true,
                         &paired_);
                    pair(*player, false, zombie, kStruggleLostCrouchAreaAction, startUpdate, kAlignPartnerFaced, false,
                         nullptr);
                }

                bites_ = true;
                if (GameFlow* flow = GameFlow::instance(); lethal_ && flow)
                    flow->deathBookkeeping(0, true);  // 0x100A20A0 -> 0x101A03E0(0, 1)
                phase_ = kPhaseBiteLeadIn;

                return kRunning;
            }

            syringeHold(*playable, false);  // 0x100A29A3
            if (crouchArea_ || !crawling) {
                // 0x100A20A0: the successful stab uses a dose and restarts carrier counting.
                if (AppInventory* inventory = grabInventory()) {
                    inventory->take(kAutoInjector, 1);
                    if (EnemyManager* enemies = EnemyManager::instance()) enemies->registrationsReset();
                }
            }

            if (!crouchArea_) {
                pair(zombie, true, *player, kThrowOffAction, startUpdate, kAlignPartnerFaced, true, &paired_);

                i32 playerAction = kThrowOffAction;
                if (crawling) playerAction = zombieDeep ? kThrowOffCrawlerDeepWaterAction : kThrowOffCrawlerAction;
                pair(*player, false, zombie, playerAction, startUpdate, kAlignOwnFacing, true, nullptr);
            } else {
                pair(zombie, true, *player, kThrowOffCrouchAreaAction, startUpdate, kAlignPartnerFaced, true, &paired_);
                pair(*player, false, zombie, kThrowOffCrouchAreaAction, startUpdate, kAlignOwnFacing, true, nullptr);
            }

            phase_ = kPhaseBite;
            return kRunning;
        }
        case kPhaseBiteLeadIn: {
            // When the lead-in pair has ended well, the bite pair starts (the kill or not)
            i32 result = kRunning;
            if (paired_.ended()) {
                if (!paired_.succeeded()) {
                    result = kFailed;
                } else {
                    paired_.release();  // 0x100942F0(the null record)
                    const u32 startUpdate = nextUpdate();
                    const bool kills = !spared(*playable);
                    i32 playerAction;
                    bool playerDone;

                    // The kills and a crawler's (out of a crouch area, killing or not): the
                    // player's camera (vt+0x12C -> +0xBC4) to its mode 2, attached to the bone
                    // (0x10193630(0))
                    CAM_PlayableActorCamera* camera = playable->camera();
                    if (!crouchArea_) {
                        pair(zombie, true, *player, kills ? kBiteLethalAction : kBiteSparedAction, startUpdate,
                             kAlignPartnerFaced, true, &paired_);
                        if (!crawling) {
                            // (a nested ternary on purpose: an if chain compiles to other instructions)
                            playerAction = !kills                       ? kBiteSparedAction
                                           : (bunny && bunny->jammer()) ? kBiteJammerLethalAction
                                                                        : kBiteLethalAction;

                            playerDone = !kills;
                            if (kills && camera) camera->thirdPersonRequest(0);
                        } else {
                            if (!kills)
                                playerAction = kBiteCrawlerSparedAction;
                            else
                                playerAction =
                                    zombieDeep ? kBiteCrawlerDeepWaterLethalAction : kBiteCrawlerLethalAction;

                            playerDone = !kills;
                            if (camera) camera->thirdPersonRequest(0);
                        }
                    } else {
                        playerAction = kills ? kBiteCrouchAreaLethalAction : kBiteCrouchAreaSparedAction;
                        playerDone = !kills;
                        if (kills && camera) camera->thirdPersonRequest(0);
                        pair(zombie, true, *player, playerAction, startUpdate, kAlignPartnerFaced, true, &paired_);
                    }

                    pair(*player, false, zombie, playerAction, startUpdate, kAlignOwnFacing, playerDone, nullptr);
                    phase_ = kPhaseBite;
                }
            }

            // The zombie's puppet in signal list 1012: the player's weapon put away at once
            // (0x100E5A40(−1))
            if (zombiePuppet && zombiePuppet->signalNow(kSignalListWeaponAway)) playable->lowerWeapon(-1.0f);
            return result;
        }
        case kPhaseBite: {
            // The bite pair runs; the bite lands on its hit signal or at its end, then the zombie feeds on a dead
            // player or the grab is done
            if (paired_.ended()) {
                bite(*player);
                if (!paired_.succeeded()) return kFailed;

                // A dead player (and the game flags' bit 6 clear): the zombie feeds, behaviour 0x3E
                // (0x10092E90: the table's, else the default) with 0x20000F (0x200027 in a crouch
                // area), b2 set (0x10091DB0)
                if (player->health() <= 0.0f) {
                    std::unique_ptr<Behaviour> behaviour = zombie.behaviourTable().create(kBehaviourPlayGeneric);
                    if (!behaviour) behaviour = std::make_unique<BehaviourPlayGeneric>();
                    if (auto* playGeneric = dynamic_cast<BehaviourPlayGeneric*>(behaviour.get()))
                        playGeneric->configure(crouchArea_ ? kFeedCrouchAreaAction : kFeedAction, false, true, -1);
                    zombie.startDirect(paired_, std::move(behaviour));
                    phase_ = kPhaseFeed;

                    return kRunning;
                }

                return kDone;
            }

            // The bite's hit: the zombie's puppet's signal list 1001 (+0x144)
            if (zombiePuppet && zombiePuppet->hitSignal()) bite(*player);
            return kRunning;
        }
        case kPhaseFeed:
            if (!paired_.ended()) return kRunning;
            return paired_.succeeded() ? kDone : kFailed;
        default:
            return kRunning;
    }
}

i32 BehaviourGrab::updateRemote(Actor& player) {
    // Ours (co-op, coop.md 12.72): the grab of a guest's body, the zombie's side of the phases as update's (the body runs no behaviours),
    // and each phase's player side told to the guest (CoopLink::grabStepSend), whose own player plays it; the counter comes from the
    // guest (coopCounter); the bite is the guest's
    Actor& zombie = *owner_;
    auto* bunny = dynamic_cast<BunnyActor*>(owner_);
    Puppet* zombiePuppet = owner_->puppet();
    const bool crawling = zombiePuppet && zombiePuppet->category(kCrawlerCategory);
    const bool zombieDeep = zombiePuppet && zombiePuppet->inDeepWater();
    const bool injector = !crawling || crouchArea_;
    auto both = [&](i32 zombieSide, i32 playerSide, bool playerDone, u8 flags) {
        pair(zombie, true, player, zombieSide, nextUpdate(), kAlignPartnerFaced, true, &paired_, true);
        CoopLink::grabStepSend(player, bunny, playerSide, playerDone, flags);
    };
    switch (phase_) {
        case kPhaseStart:
            both(kGrabAction, crawling ? kGrabCrawlerAction : kGrabAction, false, 0);
            phase_ = (crawling || struggle_) ? kPhaseGrab : kPhaseBiteLeadIn;
            return kRunning;
        case kPhaseGrab: {
            if (!paired_.ended()) return kRunning;
            if (!paired_.succeeded()) return kFailed;

            i32 playerAction = struggle_ ? kStrugglePlayerCounterAction : kStruggleAction;
            if (crawling) playerAction = zombieDeep ? kStruggleCrawlerDeepWaterAction : kStruggleCrawlerAction;
            const u8 flags = struggle_ ? CoopLink::kGrabStepPrompt | (injector ? CoopLink::kGrabStepInjector : 0) : 0;
            both(kStruggleAction, playerAction, false, flags);
            phase_ = kPhaseStruggle;
            thrownOff_ = false;
            return kRunning;
        }
        case kPhaseStruggle: {
            if (!paired_.ended()) return kRunning;
            if (!paired_.succeeded()) return kFailed;

            if (!(struggle_ && thrownOff_)) {
                i32 playerAction = kStruggleLostAction;
                if (crawling)
                    playerAction = zombieDeep ? kStruggleLostCrawlerDeepWaterAction : kStruggleLostCrawlerAction;
                both(kStruggleLostAction, playerAction, false, 0);
                bites_ = true;
                phase_ = kPhaseBiteLeadIn;
                return kRunning;
            }

            i32 playerAction = kThrowOffAction;
            if (crawling) playerAction = zombieDeep ? kThrowOffCrawlerDeepWaterAction : kThrowOffCrawlerAction;
            if (injector)
                if (EnemyManager* enemies = EnemyManager::instance()) enemies->registrationsReset();
            both(kThrowOffAction, playerAction, true, injector ? CoopLink::kGrabStepInjected : 0);
            phase_ = kPhaseBite;
            return kRunning;
        }
        case kPhaseBiteLeadIn: {
            if (!paired_.ended()) return kRunning;
            if (!paired_.succeeded()) return kFailed;

            paired_.release();
            i32 playerAction;
            if (!crawling)
                playerAction = (bunny && bunny->jammer()) ? kBiteJammerLethalAction : kBiteLethalAction;
            else
                playerAction = zombieDeep ? kBiteCrawlerDeepWaterLethalAction : kBiteCrawlerLethalAction;
            // (the kill's camera: the player's third person, as update's thirdPersonRequest)
            both(kBiteLethalAction, playerAction, false, CoopLink::kGrabStepThirdPerson);
            phase_ = kPhaseBite;
            return kRunning;
        }
        case kPhaseBite:
            if (paired_.ended()) {
                bite(player);
                return paired_.succeeded() ? kDone : kFailed;
            }

            if (zombiePuppet && zombiePuppet->hitSignal()) bite(player);
            return kRunning;
        default:
            return kDone;
    }
}

bool BehaviourGrab::coopCounter(u8 from) {
    auto* target = dynamic_cast<PlayableActor*>(entityOfRef(target_));
    if (!remote_ || !struggle_ || phase_ != kPhaseStruggle || thrownOff_ || !target || !target->player() ||
        target->player()->index != from)
        return false;
    thrownOff_ = true;
    return true;
}

bool BehaviourGrab::coopHasDose() {
    const AppInventory* inventory = grabInventory();
    return inventory && inventory->countOf(kAutoInjector) > 0;
}

void BehaviourGrab::coopInject() {
    if (AppInventory* inventory = grabInventory()) inventory->take(kAutoInjector, 1);
    if (EnemyManager* enemies = EnemyManager::instance()) enemies->registrationsReset();
}

void BehaviourGrab::coopCounterPrompt(bool on, bool injector) {
    // Ours (co-op): the struggle's prompt on a guest's own machine, as update shows it (menu file 5, the crawler's line, its icon)
    Hud* hud = gameHud();
    if (!hud) return;
    if (!on) {
        hud->activeTextSet(false, "", -1);
        return;
    }

    const PlayerManager* players = PlayerManager::instance();
    const Player* local = players ? players->player(0) : nullptr;
    const PlayerManager* controller = local ? local->controller : nullptr;
    StringStruct message;
    message.owner = players ? players->localizationMenuBank() : 0;
    message.txtRank = kStruggleTextFile;
    message.txdRank = injector ? kStruggleTextInjector : kStruggleTextCrawler;
    const i32 icon =
        controller ? Hud::icon(controller->inputType(), injector ? kCounterWithInjector : kCounterCrawler, 0) : 1;
    hud->activeTextSet(true, message.text(), icon);
}

bool BehaviourGrab::coopCounterPressed(bool injector) {
    // Ours (co-op): the counter's press on a guest's own machine, as update reads it (gameplay set 0, down and changed)
    const PlayerManager* players = PlayerManager::instance();
    const Player* local = players ? players->player(0) : nullptr;
    const PlayerManager* controller = local ? local->controller : nullptr;
    const u32 action = injector ? kCounterWithInjector : kCounterCrawler;
    return controller && (!injector || coopHasDose()) && controller->held(action) && controller->changed(action);
}

void BehaviourGrab::bite(Actor& player) {
    // 0x100A3440
    if (bitten_) return;

    auto* bunny = dynamic_cast<BunnyActor*>(owner_);
    if (bites_ && remote_) {
        // A guest's player: its own machine takes the bite (the host's body of it has no health of its own)
        CoopLink::biteSend(player, bunny, lethal_ ? 0.0f : (bunny ? bunny->biteDamage() : 0.0f), lethal_);
    } else if (bites_) {
        // The player's health less m_DamageFirstattack (+0x59C), at least 0; all of it when lethal
        f32 newHealth = 0.0f;
        if (!lethal_) {
            newHealth = player.healthOf(false) - (bunny ? bunny->biteDamage() : 0.0f);  // 0x10255200(0)
            if (newHealth < 0.0f) newHealth = 0.0f;
        }

        player.healthSet(newHealth, false, true);                    // vt+0xE0(newHealth, 0, 1)
        if (player.health() <= 0.0f) player.killed(kGrabKillType);  // vt+0x15C
    }

    if (bunny) {
        // +0xE54 = m_PrepareGrab_RepelCooldown (+0xB78), +0xE58 = it ≤ 0
        bunny->idleExtraSet(bunny->repelCoolDown());
        bunny->grabCoolDownOverSet(bunny->repelCoolDown() <= 0.0f);
    }

    if (struggle_ && thrownOff_) {
        // Thrown off: the zombie killed (vt+0xE0(0, 0, 1), 0x10254E80(0): +0x2C4 cleared); with a
        // live player (+0x1B4) and its game player (+0x328), the score's event 7 for a former
        // survivor's zombie (+0xE7A), else 2 a special one (0x10054120), else 1 (0x102A80E0 with the
        // game player's +0x1C), and its kills (+0x450) one more (rabbids::TrackingGlobalManager's
        // counters 0x13 and the zombie's kind, 0x102E1280: the rendezvous tracking's, [I] not
        // mirrored; docs/gameplay/score.md)
        owner_->healthSet(0.0f, false, true);

        auto* playable = dynamic_cast<PlayableActor*>(&player);
        Player* gamePlayer = playable ? playable->player() : nullptr;
        if (0.0f < player.health() && gamePlayer) {
            i32 event = ScoreManager::kInfected;
            if (bunny && bunny->playerZombie())
                event = ScoreManager::kFormerSurvivor;
            else if (bunny && bunny->special())
                event = ScoreManager::kSpecial;

            if (ScoreManager* score = ScoreManager::instance()) score->award(gamePlayer->index, event);
            gamePlayer->kills++;
        }
    }

    bitten_ = true;
}

void BehaviourGrab::exit(bool aborted) {
    // Ours (co-op): a guest's grab over: its player let go on its machine (coop.md 12.72)
    if (remote_)
        if (auto* target = dynamic_cast<Actor*>(entityOfRef(target_)))
            CoopLink::grabStepSend(*target, dynamic_cast<BunnyActor*>(owner_), -1, true, 0);
    // 0x100A1E80: the zombie's paired action killed unless it has ended (0x10097990), the handle
    // nulled
    if (!paired_.null()) {
        if (!paired_.ended()) paired_.kill(true);
        paired_.release();
    }

    auto* player = dynamic_cast<Actor*>(entityOfRef(target_));
    PlayableActor* playable = player ? dynamic_cast<PlayableActor*>(player->playableGet()) : nullptr;
    if (playable) {
        if (prompt_ && playable->player()) {  // (its game player, +0x328)
            if (Hud* hud = gameHud()) hud->activeTextSet(false, "", -1);
        }

        prompt_ = false;
        // A teammate can kill the attacker before the bite signal. Don't
        // apply the pending bite as part of tearing down that grab.
        const bool rescued = CoopLink::active() && owner_->health() <= 0.0f && !bitten_;
        if (bites_ && !bitten_ && !rescued) bite(*player);
        syringeHold(*playable, false);  // 0x100A2012

        // Aborted with the player alive: a paired action with no partner started on the player
        // (0x100A1970(−1, none, 0, 0, 5, the identity, 1)), which displaces its own and fails at
        // once, so its exit lets the grab go
        if (!remote_ && (aborted || rescued) && 0.0f < player->health()) {
            std::unique_ptr<Behaviour> behaviour = player->behaviourTable().create(kBehaviourPairedAction);
            if (!behaviour) behaviour = std::make_unique<BehaviourPairedPlayer>();
            if (auto* pairedAction = dynamic_cast<BehaviourPairedAction*>(behaviour.get()))
                pairedAction->configure(-1, nullptr, 0, 0, kAlignOwnFacing, true);

            BehaviourHandle droppedHandle;
            player->startDirect(droppedHandle, std::move(behaviour));
        }
    }

    if (Puppet* zombiePuppet = owner_->puppet())
        if (sharedLib::SoftCol* softCol = zombiePuppet->softColGet()) softCol->excludedSet(0, kGrabSoftColExcluded);
}

i32 BehaviourPairedBunny::update(f32, bool abort) {
    // 0x10091A60
    return pairedUpdate(abort, false, &placeThunk);
}

void BehaviourPairedBunny::exit(bool) {
    // 0x10091790
    owner_->followModeSet(0);
    if (Puppet* puppet = owner_->puppet()) puppet->updateDelegateSet(nullptr, nullptr);
}

void BehaviourPairedBunny::place() {
    // 0x10091EB0
    Puppet* puppet = owner_->puppet();
    if (!puppet) return;

    Gear::Mat4 before;
    const Gear::Mat4 placementMatrix = placement(before);
    SteeringTarget target;  // 0x100909D0

    target.pos = {placementMatrix.m[12], placementMatrix.m[13], placementMatrix.m[14]};
    target.dir = {placementMatrix.m[4], placementMatrix.m[5], placementMatrix.m[6]};
    target.up = {placementMatrix.m[8], placementMatrix.m[9], placementMatrix.m[10]};
    target.look = target.dir;
    puppet->place(target);  // vt+0xD8
}

}  // namespace Rabbids
