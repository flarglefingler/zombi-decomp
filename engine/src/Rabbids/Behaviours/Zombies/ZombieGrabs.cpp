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

// ZombieGrabs (source): the grab-bite and the zombies' paired action (the flagged half of the old grab files).

namespace Rabbids {

namespace {

constexpr i32 kAutoInjector = 0x1FB;
constexpr u32 kCounterWithInjector = 4;
constexpr u32 kCounterCrawler = 0x16;

void syringeHold(PlayableActor& actor, bool hold) {
    if (auto* puppet = instanceOf<HumanPuppetFPS>(actor.puppetContextObject(0))) puppet->syringeHoldSet(hold);
}

AppInventory* grabInventory() {
    const DRCManager* manager = DRCManager::instance();
    return manager ? manager->inventory() : nullptr;
}

// The managers' update count + 1 (DAT_1038D7B4 +0x34): both sides of a phase start on the next one
u32 nextUpdate() {
    const AIManager* m = AIManager::instance();
    return (m ? m->updates() : 0) + 1u;
}

// 0x101242B0 (m_CheatMode_God, or player 0's first-person puppet ignoring pafs, 0x10273FC0) or
// m_CheatMode_Buddha (+0x106C): the bite isn't lethal then
bool spared(const PlayableActor& pa) { return cheatSpared(pa.puppet()); }

}  // namespace

void BehaviourGrab::configure(const Entity* target) {
    // 0x100AE6F0
    target_ = target ? g_AIFunctionTable->OBJ_ObjRefGet(target->object) : nullptr;
}

void BehaviourGrab::pair(Actor& on, bool zombie, Actor& partner, i32 generic, u32 update, i32 align, bool done,
                         BehaviourHandle* keep) {
    std::unique_ptr<Behaviour> b = on.behaviourTable().create(0x3D);  // 0x1025D300
    if (!b) {
        if (zombie)
            b = std::make_unique<BehaviourPairedBunny>();
        else
            b = std::make_unique<BehaviourPairedPlayer>();
    }

    if (auto* p = dynamic_cast<BehaviourPairedAction*>(b.get()))
        p->configure(generic, &partner, update, 0, align, done);
    BehaviourHandle h;
    on.startDirect(keep ? *keep : h, std::move(b));  // 0x10253F60 (0x100942F0 into +0x10)
}

void BehaviourGrab::enter(bool resumed) {
    // 0x100A1BD0
    paired_.release();
    phase_ = 1;
    bitten_ = thrownOff_ = false;
    crouchArea_ = false;  // (+0x1E with it)
    prompt_ = false;
    auto* player = dynamic_cast<Actor*>(entityOfRef(target_));  // OBJ_MDFGet(0x45) -> vt+0x2C
    PlayableActor* pa = player ? dynamic_cast<PlayableActor*>(player->playableGet()) : nullptr;  // vt+0x12C
    if (pa) {
        if (pa->inCrouchArea()) crouchArea_ = true;  // vt+0x134
        syringeHold(*pa, true);  // 0x100A1CC7 -> 0x100724C0(1)
    }

    auto* bunny = dynamic_cast<BunnyActor*>(owner_);
    Puppet* zp = owner_->puppet();  // (+0xBC, vt+0x94(0))
    const bool crawling = zp && zp->category(4);  // 0x102720B0(4)

    // 0x100A1BD0: the crawler has a counter without the injector outside a crouch area.
    // Other non-jammer grabs allow a counter when the inventory has a dose.
    const AppInventory* inventory = grabInventory();
    const bool hasDose = inventory && inventory->countOf(kAutoInjector) > 0;
    struggle_ = !(bunny && bunny->jammer()) && ((!crouchArea_ && crawling) || hasDose);
    lethal_ = !(pa && spared(*pa));
    bites_ = false;
    if (!struggle_) {
        bites_ = true;
        if (GameFlow* flow = GameFlow::instance(); lethal_ && flow)
            flow->deathBookkeeping(0, true);  // 0x100A1BD0 -> 0x101A03E0(0, 1)
    }

    if (zp)
        if (sharedLib::SoftCol* s = zp->softColGet()) s->excludedSet(6, 0);  // vt+0xE0, 0x100130C0(6, 0)
    if (resumed) target_ = nullptr;  // (a resumed grab has no target: it fails)
    // (+0xC98..+0xCA4, an online content id of the zombie: the rendezvous user content store's
    // vt+0x10 (0x102CD020); not mirrored, there's no online play)
}

i32 BehaviourGrab::update(f32, bool abort) {
    // 0x100A20A0
    if (abort) return 3;
    auto* player = dynamic_cast<Actor*>(entityOfRef(target_));
    if (!player) return 2;
    auto* pa = dynamic_cast<PlayableActor*>(player->playableGet());
    if (!pa) return 2;
    Actor& zombie = *owner_;
    auto* bunny = dynamic_cast<BunnyActor*>(owner_);
    Puppet* zp = owner_->puppet();
    const bool crawling = zp && zp->category(4);
    const bool zombieDeep = zp && zp->inDeepWater();  // 0x10273F60

    switch (phase_) {
        case 1: {
            if (!pa->loweredOrNone()) return 0;  // 0x100E6D30
            const u32 f = nextUpdate();
            if (!crouchArea_) {
                pair(zombie, true, *player, 0x200001, f, 4, true, &paired_);

                // (the game flags' bit 12, the multiplayer's keyboard: PA +0x101C / +0x1020 = 0.5;
                // [I] clear)
                bool more;
                if (!pa->aiming()) {  // vt+0x1CC
                    pair(*player, false, zombie, crawling ? 0x200005 : 0x200001, f, 5, false, nullptr);
                    more = crawling;
                } else {
                    pair(*player, false, zombie, crawling ? 0x20000A : 0x200009, f, 5, false, nullptr);
                    more = crawling;
                }

                phase_ = (more || (struggle_ && !(bunny && bunny->jammer()))) ? 2 : 4;
            } else {
                pair(zombie, true, *player, 0x200022, f, 4, true, &paired_);
                pair(*player, false, zombie, 0x200022, f, 5, false, nullptr);
                phase_ = 2;
            }

            // The target's playable actor (vt+0x12C) queues m_Rumble_GrabEnter (0x100A23E5 ->
            // 0x100A3300: +0xAF0..+0xB08 to 0x102BE6B0), after the phase
            pa->rumbleGrabEnter();
            return 0;
        }
        case 2: {
            if (!paired_.ended()) return 0;  // 0x100A14D0
            if (!paired_.succeeded()) return 2;  // 0x100A1460
            const u32 f = nextUpdate();
            if (!crouchArea_) {
                pair(zombie, true, *player, 0x200018, f, 4, true, &paired_);
                i32 g;
                if (!crawling)
                    g = struggle_ ? 0x200044 : 0x200018;
                else
                    g = zombieDeep ? 0x200046 : 0x200019;
                pair(*player, false, zombie, g, f, 5, false, nullptr);
            } else {
                pair(zombie, true, *player, 0x200023, f, 4, true, &paired_);
                pair(*player, false, zombie, struggle_ ? 0x200045 : 0x200023, f, 5, false, nullptr);
            }

            if (struggle_) {
                // 0x100A20A0: menu file 5, ranks 0x9B (injector) and 0x9C (crawler).
                const PlayerManager* controller = pa->player() ? pa->player()->controller : nullptr;
                if (Hud* hud = gameHud()) {
                    StringStruct message;
                    const PlayerManager* players = PlayerManager::instance();
                    message.owner = players ? players->localizationMenuBank() : 0;
                    message.txtRank = 5;
                    message.txdRank = crawling ? 0x9C : 0x9B;
                    const u32 action = !crouchArea_ && crawling ? kCounterCrawler : kCounterWithInjector;
                    const i32 icon = controller ? Hud::icon(controller->inputType(), action, 0) : 1;
                    hud->activeTextSet(true, message.text(), icon);
                    prompt_ = true;
                }
            }

            phase_ = 3;
            thrownOff_ = false;
            return 0;
        }
        case 3: {
            if (struggle_ && !thrownOff_) {
                // 0x100A2600–0x100A2842: the action in gameplay set 0, down and changed.
                // [I] The separate +0x2D20 GamePad input is still being traced.
                const PlayerManager* controller = pa->player() ? pa->player()->controller : nullptr;
                const u32 action = !crouchArea_ && crawling ? kCounterCrawler : kCounterWithInjector;
                thrownOff_ = controller && controller->held(action) && controller->changed(action);
                if (thrownOff_ && prompt_) {
                    if (Hud* hud = gameHud()) hud->activeTextSet(false, "", -1);
                    prompt_ = false;
                }
            }

            if (!paired_.ended()) return 0;
            if (Hud* h = gameHud()) h->activeTextSet(false, "", -1);  // 0x1012E530(0, "", −1)
            prompt_ = false;
            if (!paired_.succeeded()) return 2;
            const u32 f = nextUpdate();
            if (!(struggle_ && thrownOff_)) {
                if (!crouchArea_) {
                    pair(zombie, true, *player, 0x200016, f, 4, true, &paired_);
                    i32 g = 0x200016;
                    if (crawling) g = zombieDeep ? 0x200048 : 0x200017;
                    pair(*player, false, zombie, g, f, 4, false, nullptr);
                } else {
                    pair(zombie, true, *player, 0x200025, f, 4, true, &paired_);
                    pair(*player, false, zombie, 0x200025, f, 4, false, nullptr);
                }

                bites_ = true;
                if (GameFlow* flow = GameFlow::instance(); lethal_ && flow)
                    flow->deathBookkeeping(0, true);  // 0x100A20A0 -> 0x101A03E0(0, 1)
                phase_ = 4;

                return 0;
            }

            syringeHold(*pa, false);  // 0x100A29A3
            if (crouchArea_ || !crawling) {
                // 0x100A20A0: the successful stab uses a dose and restarts carrier counting.
                if (AppInventory* inventory = grabInventory()) {
                    inventory->take(kAutoInjector, 1);
                    if (EnemyManager* enemies = EnemyManager::instance()) enemies->registrationsReset();
                }
            }

            if (!crouchArea_) {
                pair(zombie, true, *player, 0x200014, f, 4, true, &paired_);
                i32 g = 0x200014;
                if (crawling) g = zombieDeep ? 0x200047 : 0x200015;
                pair(*player, false, zombie, g, f, 5, true, nullptr);
            } else {
                pair(zombie, true, *player, 0x200024, f, 4, true, &paired_);
                pair(*player, false, zombie, 0x200024, f, 5, true, nullptr);
            }

            phase_ = 5;
            return 0;
        }
        case 4: {
            i32 r = 0;
            if (paired_.ended()) {
                if (!paired_.succeeded()) {
                    r = 2;
                } else {
                    paired_.release();  // 0x100942F0(the null record)
                    const u32 f = nextUpdate();
                    const bool kills = !spared(*pa);
                    i32 g;
                    bool done;

                    // The kills and a crawler's (out of a crouch area, killing or not): the
                    // player's camera (vt+0x12C -> +0xBC4) to its mode 2, attached to the bone
                    // (0x10193630(0))
                    CAM_PlayableActorCamera* cam = pa->camera();
                    if (!crouchArea_) {
                        pair(zombie, true, *player, kills ? 0x20000C : 0x20000B, f, 4, true, &paired_);
                        if (!crawling) {
                            g = !kills ? 0x20000B : (bunny && bunny->jammer()) ? 0x20001B : 0x20000C;
                            done = !kills;
                            if (kills && cam) cam->thirdPersonRequest(0);
                        } else {
                            g = kills ? (zombieDeep ? 0x200049 : 0x20000E) : 0x20000D;
                            done = !kills;
                            if (cam) cam->thirdPersonRequest(0);
                        }
                    } else {
                        g = kills ? 0x200026 : 0x200024;
                        done = !kills;
                        if (kills && cam) cam->thirdPersonRequest(0);
                        pair(zombie, true, *player, g, f, 4, true, &paired_);
                    }

                    pair(*player, false, zombie, g, f, 5, done, nullptr);
                    phase_ = 5;
                }
            }

            // The zombie's puppet in signal list 1012: the player's weapon put away at once
            // (0x100E5A40(−1))
            if (zp && zp->signalNow(0x3F4)) pa->lowerWeapon(-1.0f);
            return r;
        }
        case 5: {
            if (paired_.ended()) {
                bite(*player);
                if (!paired_.succeeded()) return 2;

                // A dead player (and the game flags' bit 6 clear): the zombie feeds, behaviour 0x3E
                // (0x10092E90: the table's, else the default) with 0x20000F (0x200027 in a crouch
                // area), b2 set (0x10091DB0)
                if (player->health() <= 0.0f) {
                    std::unique_ptr<Behaviour> b = zombie.behaviourTable().create(0x3E);
                    if (!b) b = std::make_unique<BehaviourPlayGeneric>();
                    if (auto* p = dynamic_cast<BehaviourPlayGeneric*>(b.get()))
                        p->configure(crouchArea_ ? 0x200027 : 0x20000F, false, true, -1);
                    zombie.startDirect(paired_, std::move(b));
                    phase_ = 6;

                    return 0;
                }

                return 1;
            }

            // The bite's hit: the zombie's puppet's signal list 1001 (+0x144)
            if (zp && zp->hitSignal()) bite(*player);
            return 0;
        }
        case 6:
            if (!paired_.ended()) return 0;
            return paired_.succeeded() ? 1 : 2;
        default:
            return 0;
    }
}

void BehaviourGrab::bite(Actor& player) {
    // 0x100A3440
    if (bitten_) return;
    auto* bunny = dynamic_cast<BunnyActor*>(owner_);
    if (bites_) {
        // The player's health less m_DamageFirstattack (+0x59C), at least 0; all of it when lethal
        f32 v = 0.0f;
        if (!lethal_) {
            v = player.healthOf(false) - (bunny ? bunny->biteDamage() : 0.0f);  // 0x10255200(0)
            if (v < 0.0f) v = 0.0f;
        }

        player.healthSet(v, false, true);                  // vt+0xE0(v, 0, 1)
        if (player.health() <= 0.0f) player.killed(0x1008001);  // vt+0x15C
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
        Player* gp = playable ? playable->player() : nullptr;
        if (0.0f < player.health() && gp) {
            const i32 event = bunny && bunny->playerZombie() ? ScoreManager::kFormerSurvivor
                              : bunny && bunny->special()    ? ScoreManager::kSpecial
                                                             : ScoreManager::kInfected;

            if (ScoreManager* s = ScoreManager::instance()) s->award(gp->index, event);
            gp->kills++;
        }
    }

    bitten_ = true;
}

void BehaviourGrab::exit(bool aborted) {
    // 0x100A1E80: the zombie's paired action killed unless it has ended (0x10097990), the handle
    // nulled
    if (!paired_.null()) {
        if (!paired_.ended()) paired_.kill(true);
        paired_.release();
    }

    auto* player = dynamic_cast<Actor*>(entityOfRef(target_));
    PlayableActor* pa = player ? dynamic_cast<PlayableActor*>(player->playableGet()) : nullptr;
    if (pa) {
        if (prompt_ && pa->player()) {  // (its game player, +0x328)
            if (Hud* h = gameHud()) h->activeTextSet(false, "", -1);
        }

        prompt_ = false;
        if (bites_ && !bitten_) bite(*player);
        syringeHold(*pa, false);  // 0x100A2012

        // Aborted with the player alive: a paired action with no partner started on the player
        // (0x100A1970(−1, none, 0, 0, 5, the identity, 1)), which displaces its own and fails at
        // once, so its exit lets the grab go
        if (aborted && 0.0f < player->health()) {
            std::unique_ptr<Behaviour> b = player->behaviourTable().create(0x3D);
            if (!b) b = std::make_unique<BehaviourPairedPlayer>();
            if (auto* p = dynamic_cast<BehaviourPairedAction*>(b.get())) p->configure(-1, nullptr, 0, 0, 5, true);
            BehaviourHandle h;
            player->startDirect(h, std::move(b));
        }
    }

    if (Puppet* zp = owner_->puppet())
        if (sharedLib::SoftCol* s = zp->softColGet()) s->excludedSet(0, 6);
}

i32 BehaviourPairedBunny::update(f32, bool abort) {
    // 0x10091A60
    return pairedUpdate(abort, false, &placeThunk);
}

void BehaviourPairedBunny::exit(bool) {
    // 0x10091790
    owner_->followModeSet(0);
    if (Puppet* p = owner_->puppet()) p->updateDelegateSet(nullptr, nullptr);
}

void BehaviourPairedBunny::place() {
    // 0x10091EB0
    Puppet* p = owner_->puppet();
    if (!p) return;
    Gear::Mat4 before;
    const Gear::Mat4 m = placement(before);
    SteeringTarget t;  // 0x100909D0

    t.pos = {m.m[12], m.m[13], m.m[14]};
    t.dir = {m.m[4], m.m[5], m.m[6]};
    t.up = {m.m[8], m.m[9], m.m[10]};
    t.look = t.dir;
    p->place(t);  // vt+0xD8
}

}  // namespace Rabbids
