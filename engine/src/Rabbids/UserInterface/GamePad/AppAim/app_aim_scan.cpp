// rabbids::APPAim's scan (mode 3, 0x101DBA40): the candidates, the focus, the scan's progress, its
// analysis and result, and the sounds (docs/gameplay/scanner.md 4).
#include "Abi/io.h"
#include "Rabbids/Managers/score_manager.h"
#include "Rabbids/Managers/ressources_manager.h"
#include "Rabbids/Managers/achievement_manager.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppAim/app_aim.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/minimap.h"
#include "Rabbids/Entity/entity.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"
#include "Rabbids/UserInterface/Hud/hud_element.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

namespace {

constexpr i64 kNoFlags = i64(0xFFFFFFFFu);  // the helper's play flags (0x10039F00's −1, 0)

// 0x101D8360: the reveal of an analysed focus: its timer (+0x384) counted, its value from `from`
// toward `to` over `length` seconds
i32 reveal(f32* timer, i32 from, i32 to, f32 dt, f32 length) {
    *timer = dt + *timer;
    const f32 r0 = *timer / length;
    f32 r = r0;
    if (r0 < 0.0f) r = 0.0f;
    if (1.0f - r0 < 0.0f) r = 1.0f;
    i32 v = i32(f32(to - from) * r) + from;
    if (to - 1 < v) v = to;

    return v;
}

}  // namespace

void APPAim::scanUpdate(f32 dt) {
    // 0x101DBA40
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    textsLoad();  // 0x101DB200

    // The DRC manager's dps_application_scanner shown (FIRe vt+0x74 on player 4)
    if (manager_ && g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->movieElementSetVisible(4, manager_->scannerElement(), true);
    levelsUpdate();  // 0x101DCFF0
    if (!m_ScannerEnabled) {
        closingStart(dt);  // vt+0xA0
        return;
    }

    analysing_ = false;  // +0x398
    tagsUsed_ = 0;       // +0x358

    // (+0x3C8 cleared)
    // Once a frame (the AI manager's update count, +0x558)
    const AIManager* am = AIManager::instance();
    const u32 frame = am ? am->updates() : 0;
    if (frame == lastUpdate_) return;
    lastUpdate_ = frame;
    focusTested_ = 0;
    scanningSound_ = decreasingShown_ = false;  // +0x344 as a word
    rays_ = 0;

    // The camera's position (CAM_ViewPosGet(0)). (The pad's cursor in 3D, CAM_View2Dto3D with +0x30C, isn't
    // read: the GamePad's)
    core::Vec3 camera;
    ai.CAM_ViewPosGet(0, &camera);
    std::vector<Target> list;
    bool readyToScan = player_ && controller_;  // (+0x98 and its +0x34)
    u32 inCircle = 0;

    if (readyToScan) {
        // (+0x3C0 cleared.) The DRC manager's +0x6E0 0x1000000 as the look's (+0x3B9); with it, the blue
        // light placed (0x101D8520)
        if (manager_) manager_->eventBitSet(0x1000000u, scannerShown_);
        if (scannerShown_) blueLightPlace();

        // The player's position (the game player's 0x1019A150: its actor's)
        const core::Vec3 player = player_->actor ? player_->actor->object->posGet() : core::Vec3{};
        const f32 range2 = m_scannerDistanceDetection * m_scannerDistanceDetection;

        // The game manager's list (0x100446C0's copy)
        if (const GameManager* gm = GameManager::instance())
            for (OBJRef* r : gm->scannables()) list.push_back({r, nullptr});
        for (const Target& e : list) {
            OBJ* o = e.object();
            if (!o) continue;
            if (ai.OBJ_IsApply(o) == 0) continue;  // (the object's vt+0x68)
            ScannerPickable* p = instanceOf<ScannerPickable>(o);  // 0x1001B0F0
            if (!p) continue;

            // A minimap objective's always within reach, once (with the players list, DAT_103952F4) its
            // objectives list it (0x101D8210: +0x1124, which the objective's start and ApplyOn_CB /
            // ApplyOff_CB fill and empty)
            const bool objective = p->type() == ScannerPickable::kMiniMapObjective;
            if (objective)
                if (const PlayerManager* pm = PlayerManager::instance()) {
                    bool listed = false;
                    for (const auto& e : pm->minimapObjectives())
                        listed = listed || (e.object && ai.SCR_ObjRefResolve(e.object) == o);
                    if (!listed) continue;
                }
            f32 reach2 = range2;
            if (p->overrideMinDistance()) reach2 = p->minDistance() * p->minDistance();
            core::Vec3 pos{};  // (0x50's starts at zero)
            OBJRef* ref = nullptr;
            const i32 type = p->type();

            if (type == ScannerPickable::kZombie) {
                // A zombie's: m_detectZombies; its eye (the entity's vt+0x5C) and its first puppet's object
                if (!m_detectZombies) continue;
                Entity* en = instanceOf<Entity>(o);  // 0x10049490
                if (!en) continue;
                pos = en->eye();
                const Puppet* pp = en->puppet() ? en->puppet()->puppetOfKind(0) : nullptr;  // +0xBC vt+0x94(0)
                if (!pp || !pp->object) continue;
                ref = ai.OBJ_ObjRefGet(pp->object);
            } else {
                bool detect = false;
                if (!blockerType(type)) {
                    switch (type) {
                        case ScannerPickable::kLoot:
                        case 0x4B:
                        case 0x4D:
                        case 0x4E:
                            detect = m_detectMessages;
                            break;
                        case ScannerPickable::kCctvHub:
                        case ScannerPickable::kCctvHubAnalysed:
                            detect = m_detectCCTV;
                            break;
                        default:
                            detect = m_detectPickUpAndContainers;
                            break;
                    }
                } else {
                    detect = m_detectBlockers;
                }

                if (!detect) continue;

                // A destructible's (0x50, 0x51) its own point (0x1004EA90, 0x10181990: [I] not mirrored, the
                // zero vector); the others' their object's position
                if (type != ScannerPickable::kDestructible && type != ScannerPickable::kDestructibleAlt)
                    pos = o->posGet();
                ref = ai.OBJ_ObjRefGet(o);
            }

            const core::Vec3 d{pos.x - player.x, pos.y - player.y, pos.z - player.z};
            if (objective || d.y * d.y + d.x * d.x + d.z * d.z < reach2) {
                // A candidate unless it's one already (0x101DD380)
                bool known = false;
                for (const Target& c : candidates_)
                    if (c.ref == ref) known = true;
                if (!known) candidates_.push_back({ref, p});
            }
        }

        // The candidates' tests (0x101D8B20), after 0.05 s on; one whose object is gone dropped (0x101D4810)
        if (0.05f < scanTime_) {
            for (size_t i = 0; i < candidates_.size();) {
                const Target c = candidates_[i];
                if (!c.object()) {
                    candidates_.erase(candidates_.begin() + std::ptrdiff_t(i));
                    continue;
                }

                if (c.pickable && !c.pickable->retired()) targetTest(dt, c, camera, player, &inCircle);
                i++;
            }
        }
        // (The virucide glands' markers past the count used, +0x3A8 / +0x3B4: render and apply off; [I]
        // none here)

        OBJ* scanningObj = scanning_.object();
        OBJ* focusObj = focus_.object();
        ScannerPickable* focusP = focus_.pickable;
        OBJ* decreasingObj = decreasing_.object();

        if (focusTested_ == 0) {
            // No focus this frame: the scan in progress drops (its progress decreasing), the focus cleared
            if (scanningObj) {
                decreasing_ = scanning_;
                scanning_.clear();
                scanningObj = nullptr;
                decreasingObj = decreasing_.object();
            }

            if (focusObj) {
                focusClear();  // 0x101DB310(0)
                bestDistance_ = 1e6f;
                bestScreen_ = 99.9f;
                focusObj = nullptr;
                focusP = nullptr;
            }
        }

        // With a focus: analysed at this level (0x101D8A10, +0x398); it may be scanned unless the game
        // flags' bit 4 is set ([I] the game flags are 0, docs/deviations.md T18)
        bool mayScan = false;
        if (focusObj) {
            analysing_ = analysable(focusP->type());
            mayScan = true;
        }

        bool notOver = false;  // local_20
        auto tryStart = [&]() {
            if (!focusObj) return;
            if (!scanOver(focusP) && (mayScan || (decreasingObj && decreasingObj == focusObj))) {
                // The focus scanned (+0x328), being scanned (+0xC1); its progress kept when it was decreasing
                scanning_ = focus_;
                if (scanning_.pickable) scanning_.pickable->scanningSet(true);
                if (!decreasingObj || decreasingObj != focusObj) progress_ = 0.0f;
                decreasing_.clear();
                scanningObj = scanning_.object();
                decreasingObj = nullptr;
            }

            notOver = !scanOver(focusP);
        };

        if (!scanningObj) {
            tryStart();
        } else {
            if (!mayScan) {
                decreasing_ = scanning_;
                scanning_.clear();
                scanningObj = nullptr;
                decreasingObj = decreasing_.object();
            }

            if (!scanningObj)
                tryStart();
            else if (focusObj)
                notOver = !scanOver(focusP);
        }

        // The pickable shown: the scanned one, else the decreasing one, else the focus
        const Target* shown = scanningObj ? &scanning_ : decreasingObj ? &decreasing_ : focusObj ? &focus_ : nullptr;
        if (lootState_ == 1) {
            // (The loot's sequence, type 0xB, 0x1012A650 with its timer: [I] the containers aren't mirrored,
            // lootState_ is never 1)
        } else if (shown) {
            const Target target = *shown;
            ScannerPickable* p = target.pickable;
            OBJ* object = target.object();
            const i32 type = p->type();

            if (!scanningObj) {
                if (!decreasingObj) {
                    // The focus alone: its detection (2), or, with nothing left to scan, its reveal (0x66 to
                    // 0xB4 over 2.5 s, +0x380 at its end), then 0xB4 (0xB5 a message's 0x4B, 0x4D, 0x4E; 0xB6 a
                    // loot's, whose reveal with its sequence, 0xB7 .. 0x105, isn't mirrored); the last argument
                    // 0 but for a message's or a loot's
                    i32 progress = 2;
                    i32 last = notOver ? 1 : 0;
                    const bool message = type == 0x4B || type == 0x4D || type == 0x4E;
                    const bool loot = type == ScannerPickable::kLoot;

                    if (scanOver(p)) {
                        if (!focusOver_) {
                            progress = reveal(&revealTime_, 0x66, 0xB4, dt, 2.5f);
                            if (progress == 0xB4) {
                                focusOver_ = true;
                                lootState_ = 0;
                            }
                        }

                        if (focusOver_) progress = loot ? 0xB6 : message ? 0xB5 : 0xB4;  // (+0x3C8 set)
                        last = (message || loot) ? 1 : 0;
                    }

                    display(true, progress, &target, last);
                    // (The loot's use, type 0xB: [I] not mirrored)
                } else {
                    // The decreasing one: its progress down by dt / m_targetScanDecreaseDuration; at 0 back
                    // to none (0x101E0800(0, 1)), no longer scanned
                    progress_ = progress_ - dt / m_targetScanDecreaseDuration;
                    if (0.0f < progress_) {
                        decreasingShown_ = true;
                        i32 pct = i32((progress_ / progressDuration_) * 100.0f);
                        if (pct < 0x67) {
                            if (pct < 3) pct = 3;
                        } else {
                            pct = 0x66;
                        }

                        display(true, pct, &target, notOver ? 1 : 0);
                    } else {
                        p->stateSet(ScannerPickable::kNone, true);
                        p->scanningSet(false);
                        progress_ = 0.0f;
                        decreasing_.clear();
                        deviceScan_ = false;
                        display(true, 2, &target, notOver ? 1 : 0);
                    }
                }
            } else {
                // The scan: its contents' count (0x101DA670 with the index −1), which its mark takes;
                // detecting (1) or analysing (3); its duration (0x101DAFF0, +0x288); its time counted, at
                // most the duration + 0.0001
                std::string infoName, infoDetails;
                i32 contents = 0, infoIcon = 0;
                targetInfo(target, &infoName, &infoDetails, &contents, -1, &infoIcon);

                p->stateSet(analysing_ ? ScannerPickable::kAnalysing : ScannerPickable::kDetecting, true);
                const f32 duration = scanDuration(p);
                progressDuration_ = duration;
                progress_ = dt + progress_;
                if (duration < progress_) progress_ = duration + 0.0001f;
                if (progress_ <= duration) {
                    scanningSound_ = true;  // +0x344
                    if (doorHackingDevice(p)) deviceScan_ = true;
                    i32 pct = i32((progress_ / duration) * 100.0f);
                    if (pct < 3) pct = 3;
                    display(true, pct, &target, notOver ? 1 : 0);
                } else {
                    // Done: analysed once (4, not persistent), analysed (5) or detected (2); the result
                    // (0x101DFB80); a persistent one's mark (0x101DF190(the target, its contents' count,
                    // none, 0, 0): the game manager's markers)
                    p->scanningSet(false);
                    const i32 state = !p->persistant() ? ScannerPickable::kAnalysedOnce
                                      : analysing_     ? ScannerPickable::kAnalysed
                                                       : ScannerPickable::kDetected;

                    p->stateSet(state, true);
                    p->result(object);
                    if (p->persistant()) p->mark(object, contents, nullptr, 0, 0);
                    display(true, 0x66, &target, notOver ? 1 : 0);
                    scanning_.clear();

                    // The scan's sound into +0x514: 5 for an item 0x33 / 0x34, 4 for a zombie, else 3
                    const i32 item = (type == 0x33 || type == 0x34) ? 5 : type == ScannerPickable::kZombie ? 4 : 3;
                    sounds_.play(oneShots_, item, object, 0, false, kNoFlags, -1, -1, 0);
                    if (p->type() == ScannerPickable::kCctvHubAnalysed && p->analysed()) {
                        // A CCTV hub analysed: item 1 of its object's sound kit (OBJ_MDFGet class 0x16, SND_Play);
                        if (MDF* kit = ai.OBJ_MDFGet(p->object, 0x16, 0)) ai.SND_Play(kit, 1, p->object, 0);
                        if (PlayerManager* pm = PlayerManager::instance()) {
                            u8 last = 0, scanned = 0;
                            if (const RessourcesManager* resources = RessourcesManager::instance())
                                resources->scannedCount(&last, &scanned);  // 0x102C4420
                            if (last == scanned)
                                if (AchievementManager* achievements = AchievementManager::instance())
                                    achievements->award(15);
                            if (pm->player(0))
                                if (ScoreManager* score = ScoreManager::instance()) score->award(0, ScoreManager::kHub);
                        }
                    }
                }
            }
        } else {
            // Nothing: the scanner's HUD idle (1), the lines hidden
            display(true, 1, nullptr, 1);
            linesClear(4);
        }

        // The tags past those used this frame removed (RemoveScanTagEvent("scanTag_%d") on player 4)
        while (tagsUsed_ < tags_.size()) {
            const std::string name = "scanTag_" + std::to_string(tags_.size() - 1);
            if (g_FIRe_FIRe_Interface) {
                const char* arg = name.c_str();
                g_FIRe_FIRe_Interface->eventCall(4, "RemoveScanTagEvent", 1, &arg);
            }

            tags_.pop_back();
        }

        // A new focus: the sound 2
        if (focus_.object() && focus_.object() != previousFocus_.object())
            sounds_.play(oneShots_, 2, object, 0, false, kNoFlags, -1, -1, 0);
        inCircle_ = inCircle;  // +0x550
    }

    // LAB_101DCBCC: the minimap's application cached (+0x2A0) once the DRC manager has one
    if (!minimap_ && manager_)
        if (DRCApplication* a = manager_->applicationAt(DRCManager::kMiniMap)) minimap_ = static_cast<MiniMap*>(a);

    // The scan's loop (item 10 into +0x53C) while scanning
    if (!scanningSound_) {
        if (scanPlaying_) {
            soundListStop(scanLoop_);
            scanPlaying_ = false;
        }
    } else if (!scanPlaying_) {
        sounds_.play(scanLoop_, 10, object, 0, false, kNoFlags, -1, -1, 0);
        scanPlaying_ = true;
    }

    previousFocus_ = focus_;

    // The ambient's parameter 0x6E: 1 while the device moves, 0 once still for 0.25 s. On PC (no
    // GamePad, io vt+0x18 −1) the motion is the Xbox pad's right stick's x (only rightward counts)
    if (io::Interface* io = g_io_Interface) {
        f32 m = 0.0f;
        if (io->drcPadIndex() == -1) {
            core::Vec3 stick;
            io->padStick(&stick, io->xboxPadIndex(), 1);  // vt+0x30(pad, 1)
            m = stick.x;
            if (m - 0.0f < 0.0f) m = 0.0f;
        }

        // (the GamePad's gyro, its +0x2D04 / +0x2D08 / +0x2D0C: [I] none on PC)
        if (0.25f < m) stillTime_ = 0.0f;
        const f32 before = stillTime_;
        stillTime_ = before + dt;
        soundListParamSet(ambient_, 0x6E, 0.25f <= before + dt ? 0.0f : 1.0f);
    }
}

}  // namespace rabbids
