// AppAimScan.cpp: the scanner's scan, once a frame (rabbids::APPAim::scanUpdate, 0x101DBA40; the scanner is the
// aim application's mode 3). scanUpdate gathers the candidates the game manager lists within reach, tests each
// one (APPAim::targetTest, 0x101D8B20: on screen, in sight, its tag on the HUD) so one becomes the focus, then
// runs the scan of the focus (its progress, analysis and result) and the scanner's sounds. tagFrame (0x101D5BD0)
// is the frame of a candidate's tag.
// Was: app_aim_scan.cpp, app_aim_scan_target.cpp.
// Docs: docs/gameplay/scanner.md 4.

#include <cmath>
#include <vector>

#include "Abi/Input.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/Puppet.h"
#include "Abi/Physics.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/Gameplay/GPE_Raven.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickableKinds.h"
#include "Rabbids/Managers/GameMaterialManagers.h"
#include "Rabbids/Player/HumanPuppetFPS/HumanPuppetFPS.h"

namespace Rabbids {

// rabbids::APPAim's scan (mode 3, 0x101DBA40): the candidates, the focus, the scan's progress, its
// analysis and result, and the sounds (docs/gameplay/scanner.md 4).
namespace {

constexpr i64 kNoFlags = i64(0xFFFFFFFFu);  // the helper's play flags (0x10039F00's −1, 0)

// The GamePad's HUD (FIRe player 4): the scan's tags
constexpr u32 kGamePadHudPlayer = 4;

// The DRC manager's +0x6E0 event bit the scanner's look sets (0x101DBA40; 0x101D8640 / 0x101D88C0)
constexpr u32 kEventScannerLook = 0x1000000u;

// A puppet's kind (+0x288): the two persons' puppets the sight ray leaves out
constexpr int kPuppetKindFirstPerson = 1;
constexpr int kPuppetKindThirdPerson = 2;

// The scan's time (+0x3A0) before the candidates' tests start
constexpr f32 kTestsStartTime = 0.05f;

// The focus's distance² and distance from the screen's centre when there is none
constexpr f32 kNoFocusDistance2 = 1e6f;
constexpr f32 kNoFocusScreenDistance = 99.9f;

// The scanner pickable types the scan treats alike (docs/gameplay/scanner.md 2); the others are the enumerators
// of ScannerPickable::Type. The two item types the pickups name (ScannerPickableKinds.cpp)
constexpr i32 kPickupTypeItem302 = 0x33;
constexpr i32 kPickupTypeMineTrap = 0x34;

// The HUD's progress values (display's second argument, 0x101D9960): 1 idle, 2 detected, 3 to 0x66 the scan's
// percentage (at least 3), then the reveal of a known one from 0x66 to 0xB4 and what stays shown
constexpr i32 kProgressIdle = 1;
constexpr i32 kProgressDetected = 2;
constexpr i32 kProgressLeast = 3;
constexpr i32 kProgressScanDone = 0x66;
constexpr i32 kProgressRevealEnd = 0xB4;
constexpr i32 kProgressKnownMessage = 0xB5;  // a message's (0x4B, 0x4D, 0x4E)
constexpr i32 kProgressKnownLoot = 0xB6;     // a loot's
constexpr f32 kRevealSeconds = 2.5f;         // the reveal's length (0x101D8360)

// The scan's last moment: the progress may pass the duration by this much (0x101DBA40)
constexpr f32 kScanOvershoot = 0.0001f;

// The scan's sounds: the sound helper's items (+0x514 the one shots, +0x53C the loop)
constexpr i32 kSoundScanDoneOther = 3;   // the scan done, any other target
constexpr i32 kSoundScanDoneZombie = 4;  // a zombie's
constexpr i32 kSoundScanDoneItem = 5;    // an item 0x33 / 0x34's
constexpr i32 kSoundNewFocus = 2;        // a new focus
constexpr i32 kSoundScanLoop = 10;       // while scanning (+0x53C)

// A CCTV hub analysed: item 1 of its object's sound kit (OBJ_MDFGet class 0x16, SND_Play), the achievement when
// every binding is scanned ([I] named by its use; 0x101DFB80)
constexpr i64 kSoundKitModifierClass = 0x16;
constexpr u32 kAchievementAllHubsScanned = 15;

// The ambient's parameter 0x6E: 1 while the device moves, 0 once still for 0.25 s (the stick's motion past 0.25)
constexpr i32 kAmbientMotionParameter = 0x6E;
constexpr f32 kStickMotionThreshold = 0.25f;
constexpr f32 kStillSeconds = 0.25f;

// The scanner's info lines (+0x340..+0x343), all hidden when nothing is shown
constexpr i32 kInfoLineCount = 4;

// 0x101D8B20: the puppet's Spine1 bone (0x8F39FA4E), the zombie's point moved 0.2 m along its horizon
constexpr u32 kSpine1 = 0x8F39FA4E;
constexpr f32 kZombiePointOffset = 0.2f;

// The sight ray's hits at most (0x101D8B20)
constexpr i32 kSightRayMaxHits = 10;

// A tag's frames (0x101D5BD0); [I] named by what each marks
constexpr i32 kTagFrameUnknown = 1;           // the default
constexpr i32 kTagFrameKnownOther = 2;        // known, nothing more specific; also no object
constexpr i32 kTagFrameItem = 3;
constexpr i32 kTagFrameZombie = 4;
constexpr i32 kTagFrameContainer = 5;
constexpr i32 kTagFrameZombieWithLoot = 6;
constexpr i32 kTagFramePlayerZombie = 7;      // a previous survivor's zombie
constexpr i32 kTagFrameCctvHub = 8;
constexpr i32 kTagFrameCctvHubAnalysed = 9;
constexpr i32 kTagFrameBlocker = 0xA;
constexpr i32 kTagFrameLoot = 0xB;
constexpr i32 kTagFrameLostItemsBag = 0xC;
constexpr i32 kTagFrameMessageUnknown = 0xE;  // a message, loot or cypher not known yet
constexpr i32 kTagFrameMessage = 0xF;         // a known message or cypher
constexpr i32 kTagFrameManholeSewer = 0x10;
constexpr i32 kTagFrameManhole = 0x11;
constexpr i32 kTagFrameDoor = 0x12;
constexpr i32 kTagFrameHiddenUntilKnown = 0x13;
constexpr i32 kTagFrameDestructible = 0x14;
constexpr i32 kTagFrameObjective = 0x15;
constexpr i32 kTagFrameObjectiveOffFloor = 0x16;

// 0x101D8360: the reveal of an analysed focus: its timer (+0x384) counted, its value from `from`
// toward `to` over `length` seconds
i32 reveal(f32* timer, i32 from, i32 to, f32 dt, f32 length) {
    *timer = dt + *timer;
    const f32 rawRatio = *timer / length;
    f32 ratio = rawRatio;
    if (rawRatio < 0.0f) ratio = 0.0f;
    if (1.0f - rawRatio < 0.0f) ratio = 1.0f;
    i32 value = i32(f32(to - from) * ratio) + from;
    if (to - 1 < value) value = to;

    return value;
}

}  // namespace

// The scan, once a frame, in the order of 0x101DBA40 (kept whole: cut into steps its code is not the same, the
// compiler laying the steps out as calls and moving the free of the candidate list; the steps are):
//   1. the texts, the scanner's level (0x101DCFF0), closing when it is not enabled, the once-a-frame guard
//   2. the candidates: the game manager's list within reach (the zombies, blockers, loot, hubs, pickups, minimap
//      objectives), kept in candidates_
//   3. their tests (targetTest, 0x101D8B20), which choose the focus
//   4. the focus kept or cleared, the scan started, kept or dropped to decreasing
//   5. the HUD for the pickable shown: the focus alone (detection, reveal), the decreasing one, the scan in
//      progress (its percent) or done (its state, result, mark, sound, hub award); else idle
//   6. the tags past those used removed, the new focus's sound
//   7. the minimap cached, the scan's loop sound, the ambient's motion parameter
void APPAim::scanUpdate(f32 dt) {
    // 0x101DBA40
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    textsLoad();  // 0x101DB200

    // The DRC manager's dps_application_scanner shown (FIRe vt+0x74 on player 4)
    if (manager_ && g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->movieElementSetVisible(kGamePadHudPlayer, manager_->scannerElement(), true);
    levelsUpdate();  // 0x101DCFF0
    if (!m_ScannerEnabled) {
        closingStart(dt);  // vt+0xA0
        return;
    }

    analysing_ = false;  // +0x398
    tagsUsed_ = 0;       // +0x358

    // (+0x3C8 cleared)
    // Once a frame (the AI manager's update count, +0x558)
    const AIManager* aiManager = AIManager::instance();
    const u32 frame = aiManager ? aiManager->updates() : 0;
    if (frame == lastUpdate_) return;
    lastUpdate_ = frame;
    focusTested_ = 0;
    scanningSound_ = decreasingShown_ = false;  // +0x344 as a word
    rays_ = 0;

    // The camera's position (CAM_ViewPosGet(0)). (The pad's cursor in 3D, CAM_View2Dto3D with +0x30C, isn't
    // read: the GamePad's)
    Gear::Vec3 camera;
    ai.CAM_ViewPosGet(0, &camera);
    std::vector<Target> scannables;
    bool readyToScan = player_ && controller_;  // (+0x98 and its +0x34)
    u32 inCircle = 0;

    if (readyToScan) {
        // (+0x3C0 cleared.) The DRC manager's +0x6E0 0x1000000 as the look's (+0x3B9); with it, the blue
        // light placed (0x101D8520)
        if (manager_) manager_->eventBitSet(kEventScannerLook, scannerShown_);
        if (scannerShown_) blueLightPlace();

        // The player's position (the game player's 0x1019A150: its actor's)
        const Gear::Vec3 player = player_->actor ? player_->actor->object->posGet() : Gear::Vec3{};
        const f32 range2 = m_scannerDistanceDetection * m_scannerDistanceDetection;

        // The game manager's list (0x100446C0's copy)
        if (const GameManager* gameManager = GameManager::instance()) {
            for (OBJRef* scannableRef : gameManager->scannables()) scannables.push_back({scannableRef, nullptr});
        }

        for (const Target& scannable : scannables) {
            OBJ* scannableObject = scannable.object();
            if (!scannableObject) continue;
            if (ai.OBJ_IsApply(scannableObject) == 0) continue;  // (the object's vt+0x68)
            ScannerPickable* pickable = instanceOf<ScannerPickable>(scannableObject);  // 0x1001B0F0
            if (!pickable) continue;

            // A minimap objective's always within reach, once (with the players list, DAT_103952F4) its
            // objectives list it (0x101D8210: +0x1124, which the objective's start and ApplyOn_CB /
            // ApplyOff_CB fill and empty)
            const bool objective = pickable->type() == ScannerPickable::kMiniMapObjective;
            if (objective) {
                if (const PlayerManager* playerManager = PlayerManager::instance()) {
                    bool listed = false;
                    for (const auto& entry : playerManager->minimapObjectives())
                        listed = listed || (entry.object && ai.SCR_ObjRefResolve(entry.object) == scannableObject);
                    if (!listed) continue;
                }
            }

            f32 reach2 = range2;
            if (pickable->overrideMinDistance()) reach2 = pickable->minDistance() * pickable->minDistance();
            Gear::Vec3 pos{};  // (0x50's starts at zero)
            OBJRef* ref = nullptr;
            const i32 type = pickable->type();

            if (type == ScannerPickable::kZombie) {
                // A zombie's: m_detectZombies; its eye (the entity's vt+0x5C) and its first puppet's object
                if (!m_detectZombies) continue;
                Entity* entity = instanceOf<Entity>(scannableObject);  // 0x10049490
                if (!entity) continue;
                pos = entity->eye();
                const Puppet* mainPuppet =
                    entity->puppet() ? entity->puppet()->puppetOfKind(0) : nullptr;  // +0xBC vt+0x94(0)
                if (!mainPuppet || !mainPuppet->object) continue;
                ref = ai.OBJ_ObjRefGet(mainPuppet->object);
            } else {
                bool detect = false;
                if (!blockerType(type)) {
                    switch (type) {
                        case ScannerPickable::kLoot:
                        case ScannerPickable::kMessage:
                        case ScannerPickable::kDeeCypher:
                        case ScannerPickable::kHiddenUntilKnown:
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
                    pos = scannableObject->posGet();
                ref = ai.OBJ_ObjRefGet(scannableObject);
            }

            const Gear::Vec3 offset{pos.x - player.x, pos.y - player.y, pos.z - player.z};
            if (objective || offset.y * offset.y + offset.x * offset.x + offset.z * offset.z < reach2) {
                // A candidate unless it's one already (0x101DD380)
                bool known = false;
                for (const Target& candidate : candidates_) {
                    if (candidate.ref == ref) known = true;
                }

                if (!known) candidates_.push_back({ref, pickable});
            }
        }

        // The candidates' tests (0x101D8B20), after 0.05 s on; one whose object is gone dropped (0x101D4810)
        if (kTestsStartTime < scanTime_) {
            for (size_t i = 0; i < candidates_.size();) {
                const Target candidate = candidates_[i];
                if (!candidate.object()) {
                    candidates_.erase(candidates_.begin() + std::ptrdiff_t(i));
                    continue;
                }

                if (candidate.pickable && !candidate.pickable->retired())
                    targetTest(dt, candidate, camera, player, &inCircle);
                i++;
            }
        }
        // (The virucide glands' markers past the count used, +0x3A8 / +0x3B4: render and apply off; [I]
        // none here)

        OBJ* scanningObj = scanning_.object();
        OBJ* focusObj = focus_.object();
        ScannerPickable* focusPickable = focus_.pickable;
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
                bestDistance_ = kNoFocusDistance2;
                bestScreen_ = kNoFocusScreenDistance;
                focusObj = nullptr;
                focusPickable = nullptr;
            }
        }

        // With a focus: analysed at this level (0x101D8A10, +0x398); it may be scanned unless the game
        // flags' bit 4 is set ([I] the game flags are 0, docs/deviations.md T18)
        bool mayScan = false;
        if (focusObj) {
            analysing_ = analysable(focusPickable->type());
            mayScan = true;
        }

        bool notOver = false;  // local_20
        auto tryStart = [&]() {
            if (!focusObj) return;
            if (!scanOver(focusPickable) && (mayScan || (decreasingObj && decreasingObj == focusObj))) {
                // The focus scanned (+0x328), being scanned (+0xC1); its progress kept when it was decreasing
                scanning_ = focus_;
                if (scanning_.pickable) scanning_.pickable->scanningSet(true);
                if (!decreasingObj || decreasingObj != focusObj) progress_ = 0.0f;
                decreasing_.clear();
                scanningObj = scanning_.object();
                decreasingObj = nullptr;
            }

            notOver = !scanOver(focusPickable);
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
                notOver = !scanOver(focusPickable);
        }

        // The pickable shown: the scanned one, else the decreasing one, else the focus
        const Target* shown = nullptr;
        if (scanningObj)
            shown = &scanning_;
        else if (decreasingObj)
            shown = &decreasing_;
        else if (focusObj)
            shown = &focus_;

        if (lootState_ == 1) {
            // (The loot's sequence, type 0xB, 0x1012A650 with its timer: [I] the containers aren't mirrored,
            // lootState_ is never 1)
        } else if (shown) {
            const Target target = *shown;
            ScannerPickable* pickable = target.pickable;
            OBJ* targetObject = target.object();
            const i32 type = pickable->type();

            if (!scanningObj) {
                if (!decreasingObj) {
                    // The focus alone: its detection (2), or, with nothing left to scan, its reveal (0x66 to
                    // 0xB4 over 2.5 s, +0x380 at its end), then 0xB4 (0xB5 a message's 0x4B, 0x4D, 0x4E; 0xB6 a
                    // loot's, whose reveal with its sequence, 0xB7 .. 0x105, isn't mirrored); the last argument
                    // 0 but for a message's or a loot's
                    i32 progress = kProgressDetected;
                    i32 lastFlag = notOver ? 1 : 0;
                    const bool message = type == ScannerPickable::kMessage || type == ScannerPickable::kDeeCypher ||
                                         type == ScannerPickable::kHiddenUntilKnown;
                    const bool loot = type == ScannerPickable::kLoot;

                    if (scanOver(pickable)) {
                        if (!focusOver_) {
                            progress = reveal(&revealTime_, kProgressScanDone, kProgressRevealEnd, dt, kRevealSeconds);
                            if (progress == kProgressRevealEnd) {
                                focusOver_ = true;
                                lootState_ = 0;
                            }
                        }

                        if (focusOver_) {
                            // (+0x3C8 set)
                            if (loot)
                                progress = kProgressKnownLoot;
                            else if (message)
                                progress = kProgressKnownMessage;
                            else
                                progress = kProgressRevealEnd;
                        }

                        lastFlag = (message || loot) ? 1 : 0;
                    }

                    display(true, progress, &target, lastFlag);
                    // (The loot's use, type 0xB: [I] not mirrored)
                } else {
                    // The decreasing one: its progress down by dt / m_targetScanDecreaseDuration; at 0 back
                    // to none (0x101E0800(0, 1)), no longer scanned
                    progress_ = progress_ - dt / m_targetScanDecreaseDuration;
                    if (0.0f < progress_) {
                        decreasingShown_ = true;
                        i32 percent = i32((progress_ / progressDuration_) * 100.0f);
                        if (percent < kProgressScanDone + 1) {
                            if (percent < kProgressLeast) percent = kProgressLeast;
                        } else {
                            percent = kProgressScanDone;
                        }

                        display(true, percent, &target, notOver ? 1 : 0);
                    } else {
                        pickable->stateSet(ScannerPickable::kNone, true);
                        pickable->scanningSet(false);
                        progress_ = 0.0f;
                        decreasing_.clear();
                        deviceScan_ = false;
                        display(true, kProgressDetected, &target, notOver ? 1 : 0);
                    }
                }
            } else {
                // The scan: its contents' count (0x101DA670 with the index −1), which its mark takes;
                // detecting (1) or analysing (3); its duration (0x101DAFF0, +0x288); its time counted, at
                // most the duration + 0.0001
                std::string infoName;
                std::string infoDetails;
                i32 contents = 0;
                i32 infoIcon = 0;

                targetInfo(target, &infoName, &infoDetails, &contents, -1, &infoIcon);

                pickable->stateSet(analysing_ ? ScannerPickable::kAnalysing : ScannerPickable::kDetecting, true);
                const f32 duration = scanDuration(pickable);
                progressDuration_ = duration;
                progress_ = dt + progress_;
                if (duration < progress_) progress_ = duration + kScanOvershoot;
                if (progress_ <= duration) {
                    scanningSound_ = true;  // +0x344
                    if (doorHackingDevice(pickable)) deviceScan_ = true;
                    i32 percent = i32((progress_ / duration) * 100.0f);
                    if (percent < kProgressLeast) percent = kProgressLeast;
                    display(true, percent, &target, notOver ? 1 : 0);
                } else {
                    // Done: analysed once (4, not persistent), analysed (5) or detected (2); the result
                    // (0x101DFB80); a persistent one's mark (0x101DF190(the target, its contents' count,
                    // none, 0, 0): the game manager's markers)
                    pickable->scanningSet(false);

                    // (A nested ternary: an if chain compiles to other instructions here)
                    const i32 state = !pickable->persistant() ? ScannerPickable::kAnalysedOnce
                                      : analysing_            ? ScannerPickable::kAnalysed
                                                              : ScannerPickable::kDetected;

                    pickable->stateSet(state, true);
                    pickable->result(targetObject);
                    if (pickable->persistant()) pickable->mark(targetObject, contents, nullptr, 0, 0);
                    CoopLink::scanned(*pickable);  // ours (co-op, coop.md 12.65): every player's
                    display(true, kProgressScanDone, &target, notOver ? 1 : 0);
                    scanning_.clear();

                    // The scan's sound into +0x514: 5 for an item 0x33 / 0x34, 4 for a zombie, else 3
                    i32 item = kSoundScanDoneOther;
                    if (type == kPickupTypeItem302 || type == kPickupTypeMineTrap)
                        item = kSoundScanDoneItem;
                    else if (type == ScannerPickable::kZombie)
                        item = kSoundScanDoneZombie;

                    sounds_.play(oneShots_, item, targetObject, 0, false, kNoFlags, -1, -1, 0);
                    if (pickable->type() == ScannerPickable::kCctvHubAnalysed && pickable->analysed()) {
                        // A CCTV hub analysed: item 1 of its object's sound kit (OBJ_MDFGet class 0x16, SND_Play);
                        if (MDF* kit = ai.OBJ_MDFGet(pickable->object, kSoundKitModifierClass, 0))
                            ai.SND_Play(kit, 1, pickable->object, 0);
                        if (PlayerManager* playerManager = PlayerManager::instance()) {
                            u8 lastIndex = 0;
                            u8 scannedTotal = 0;
                            if (const RessourcesManager* resources = RessourcesManager::instance())
                                resources->scannedCount(&lastIndex, &scannedTotal);  // 0x102C4420
                            if (lastIndex == scannedTotal) {
                                if (AchievementManager* achievements = AchievementManager::instance())
                                    achievements->award(kAchievementAllHubsScanned);
                            }

                            if (playerManager->player(0)) {
                                if (ScoreManager* score = ScoreManager::instance()) score->award(0, ScoreManager::kHub);
                            }
                        }
                    }
                }
            }
        } else {
            // Nothing: the scanner's HUD idle (1), the lines hidden
            display(true, kProgressIdle, nullptr, 1);
            linesClear(kInfoLineCount);
        }

        // The tags past those used this frame removed (RemoveScanTagEvent("scanTag_%d") on player 4)
        while (tagsUsed_ < tags_.size()) {
            const std::string name = "scanTag_" + std::to_string(tags_.size() - 1);
            if (g_FIRe_FIRe_Interface) {
                const char* arg = name.c_str();
                g_FIRe_FIRe_Interface->eventCall(kGamePadHudPlayer, "RemoveScanTagEvent", 1, &arg);
            }

            tags_.pop_back();
        }

        // A new focus: the sound 2
        if (focus_.object() && focus_.object() != previousFocus_.object())
            sounds_.play(oneShots_, kSoundNewFocus, object, 0, false, kNoFlags, -1, -1, 0);
        inCircle_ = inCircle;  // +0x550
    }

    // LAB_101DCBCC: the minimap's application cached (+0x2A0) once the DRC manager has one
    if (!minimap_ && manager_) {
        if (DRCApplication* application = manager_->applicationAt(DRCManager::kMiniMap))
            minimap_ = static_cast<MiniMap*>(application);
    }

    // The scan's loop (item 10 into +0x53C) while scanning
    if (!scanningSound_) {
        if (scanPlaying_) {
            soundListStop(scanLoop_);
            scanPlaying_ = false;
        }
    } else if (!scanPlaying_) {
        sounds_.play(scanLoop_, kSoundScanLoop, object, 0, false, kNoFlags, -1, -1, 0);
        scanPlaying_ = true;
    }

    previousFocus_ = focus_;

    // The ambient's parameter 0x6E: 1 while the device moves, 0 once still for 0.25 s. On PC (no
    // GamePad, io vt+0x18 −1) the motion is the Xbox pad's right stick's x (only rightward counts)
    if (io::Interface* io = g_io_Interface) {
        f32 motion = 0.0f;
        if (io->drcPadIndex() == -1) {
            Gear::Vec3 stick;
            io->padStick(&stick, io->xboxPadIndex(), 1);  // vt+0x30(pad, 1)
            motion = stick.x;
            if (motion - 0.0f < 0.0f) motion = 0.0f;
        }

        // (the GamePad's gyro, its +0x2D04 / +0x2D08 / +0x2D0C: [I] none on PC)
        if (kStickMotionThreshold < motion) stillTime_ = 0.0f;
        const f32 before = stillTime_;
        stillTime_ = before + dt;
        soundListParamSet(ambient_, kAmbientMotionParameter, kStillSeconds <= before + dt ? 0.0f : 1.0f);
    }
}

// rabbids::APPAim's test of a scanner candidate (0x101D8B20) and its tag (0x101D5BD0;
// docs/gameplay/scanner.md 4).
namespace {

// 0x101D5BD0: a tag's frame (`minimap` the scanner's cached application, +0x2A0)
i32 tagFrame(const MiniMap* minimap, OBJ* object, const ScannerPickable* pickable) {
    if (!object) return kTagFrameKnownOther;
    i32 frame = kTagFrameUnknown;
    if (!pickable) return frame;
    const i32 type = pickable->type();

    // A minimap objective's: 0x16 off the minimap's floor (0x101EBAA0(object, 0)), else 0x15
    if (type == ScannerPickable::kMiniMapObjective)
        return minimap && !minimap->shownOnFloor(object, 0) ? kTagFrameObjectiveOffFloor : kTagFrameObjective;
    if (pickable->scanKnown()) {
        if (APPAim::blockerType(type)) return type == ScannerPickable::kDoor ? kTagFrameDoor : kTagFrameBlocker;
        if (type == ScannerPickable::kLostItemsBag) return kTagFrameLostItemsBag;
        if (APPAim::containerType(type)) return kTagFrameContainer;
        if (APPAim::itemType(type)) return kTagFrameItem;
        switch (type) {
            case ScannerPickable::kZombie: {
                // The object's puppet's actor (0x10140E70, +0xBC): a previous survivor's zombie (+0xE7A)
                // 7; with something in its loot callback (+0xE5C's vt+0x58) 6; else 4
                const Puppet* zombiePuppet = instanceOf<Puppet>(object);
                const BunnyActor* actor =
                    zombiePuppet ? dynamic_cast<const BunnyActor*>(zombiePuppet->entity()) : nullptr;

                if (actor && actor->playerZombie()) return kTagFramePlayerZombie;
                if (!actor || !actor->loot() || actor->loot()->entryCount() < 1) return kTagFrameZombie;

                return kTagFrameZombieWithLoot;
            }
            case ScannerPickable::kLoot:
                return kTagFrameLoot;  // ([I] the loot's 0x1017F750: 0xD)
            case ScannerPickable::kCctvHub:
                return kTagFrameCctvHub;
            case ScannerPickable::kCctvHubAnalysed:
                return kTagFrameCctvHubAnalysed;
            case ScannerPickable::kMessage:
            case ScannerPickable::kDeeCypher:
                return kTagFrameMessage;
            case ScannerPickable::kManhole: {
                // 0x101DB2B0: the DRC manager's application 24 (0x102AABF0(0x18)), the macro map's
                // current place's sewer flag (0x102141B0): 0x10 with it, else 0x11
                const DRCManager* drcManager = DRCManager::instance();
                const APPMacroMap* macroMap = drcManager ? drcManager->macroMap() : nullptr;

                return macroMap && macroMap->currentPlaceSewer() ? kTagFrameManholeSewer : kTagFrameManhole;
            }
            case ScannerPickable::kHiddenUntilKnown:
                return kTagFrameHiddenUntilKnown;
            case ScannerPickable::kDestructible:
                return kTagFrameDestructible;
            default:
                return kTagFrameKnownOther;
        }
    }

    if (type == ScannerPickable::kMessage || type == ScannerPickable::kLoot || type == ScannerPickable::kDeeCypher)
        frame = kTagFrameMessageUnknown;
    return frame;
}

}  // namespace

// Kept whole: one routine of the original (0x101D8B20) whose steps (the reach, the sight ray, the tag, the focus)
// pass their locals on; the tests are in the order of the original.
bool APPAim::targetTest(f32 dt, const Target& candidate, const Gear::Vec3& camera, const Gear::Vec3& player,
                        u32* inCircle) {
    // 0x101D8B20
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The three references it resolves first, in this order: the one being scanned (+0x328), the focus
    // (+0x370) and the decreasing one (+0x330, only released). The one being scanned is the one the test
    // favours (its range and circle with their hysteresis, no sight ray, the focus kept), not the focus
    OBJ* scanningObj = scanning_.object();
    OBJ* focusObj = focus_.object();
    OBJ* candidateObject = candidate.object();

    if (!candidateObject) return false;

    // Rendered, or its custom bit 2
    if (ai.OBJ_IsRender(candidateObject) == 0 && (ai.OBJ_CustomBitsGet(candidateObject) & 2) == 0) return false;
    f32 range = m_scannerDistanceDetection;
    if (scanningObj && scanningObj == candidateObject) range = m_scannerDistanceHysteresis + range;
    f32 range2 = range * range;
    ScannerPickable* pickable = candidate.pickable;
    const i32 type = pickable ? pickable->type() : 0;
    const MiniMap_Objective* objective = nullptr;

    if (type == ScannerPickable::kMiniMapObjective) {
        // An objective: its marker applied (its object's vt+0x68) and not left out by the lost items
        // (the save manager's +0xBF8 with the missions' +0x26: 0x101BCE00 / 0x102E6C50 / 0x102E6B40)
        objective = instanceOf<MiniMap_Objective>(candidateObject);  // 0x1001AFB0
        if (objective && (ai.OBJ_IsApply(objective->object) == 0 || objective->hiddenByLostItems())) return false;
    }

    // Its point. A zombie's (type 1; the candidate's object is its puppet's, whose rabbids::Puppet
    // 0x10140E70 finds): the puppet's Spine1 (bone 0x8F39FA4E) world matrix (0x10273E30) moved 0.2 m
    // along its horizon (MTH_M44TranslationGet, MTH_M44HorizonGet), at the torso. The others':
    // 0x101E0000 toward the player (an animal's own, 0x1004EA90 / 0x10181990),
    // m_minDistance with m_overrideMinDistance, and a loot callback's
    // animated parts out of the sight ray (0x10093150, 0x10177860)
    Gear::Vec3 pos;
    std::vector<OBJ*> lootParts;
    Puppet* zombiePuppet = instanceOf<Puppet>(candidateObject);
    const bool zombie = zombiePuppet && pickable && type == ScannerPickable::kZombie;  // (+0xE)

    if (!zombie) {
        pos = pickable ? pickable->point(false, player) : candidateObject->posGet();
        if (const auto* animal = instanceOf<GPE_Raven>(candidateObject)) pos = animal->scanPoint();
        if (pickable && pickable->overrideMinDistance()) range2 = pickable->minDistance() * pickable->minDistance();
        if (const AI_InteractiveObjectCallback* lootCallback =
                instanceOf<AI_InteractiveObjectCallback>(candidateObject))
            lootCallback->partObjectsGet(lootParts);
    } else {
        Gear::Mat4 boneMatrix;
        zombiePuppet->boneMatrixGet(kSpine1, &boneMatrix);
        pos = {boneMatrix.m[12] + boneMatrix.m[0] * kZombiePointOffset,
               boneMatrix.m[13] + boneMatrix.m[1] * kZombiePointOffset,
               boneMatrix.m[14] + boneMatrix.m[2] * kZombiePointOffset};
    }

    // Its scan's duration (+0x288)
    progressDuration_ = scanDuration(pickable);

    // On screen: its distance from the centre; within the validation circle (+0x14C, + its hysteresis
    // for the one being scanned), unless another is being scanned
    Gear::Vec3 screenPoint;
    ai.CAM_View3Dto2D(0, &pos, &screenPoint);
    const f32 offsetY = screenPoint.y - 0.5f;
    const f32 offsetX = screenPoint.x - 0.5f;
    const bool behind = screenPoint.z < 0.0f;
    const f32 screen = std::sqrt(offsetY * offsetY + offsetX * offsetX);
    f32 radius = m_targetValidationDistanceMin2D;

    if (scanningObj && scanningObj == candidateObject) radius = m_targetValidationDistanceMin2DHysteresis + radius;
    bool circle = false;
    if (screen < radius) circle = !scanningObj || scanningObj == candidateObject;

    // In reach: within the range (an objective's: outside its circle's radius − 1 for icon 1, else always)
    const Gear::Vec3 delta{pos.x - player.x, pos.y - player.y, pos.z - player.z};
    const f32 dist2 = delta.y * delta.y + delta.x * delta.x + delta.z * delta.z;
    if (type != ScannerPickable::kMiniMapObjective) {
        if (range2 < dist2 || dist2 == range2) return false;
    } else {
        if (!objective) return false;
        if (objective->icon() == 1) {
            const f32 innerRadius = objective->circleRadius() - 1.0f;
            const f32 innerRadius2 = innerRadius * innerRadius;
            if (dist2 < innerRadius2 || dist2 == innerRadius2) return false;
        }
    }

    if (behind) return false;
    if (type != ScannerPickable::kMiniMapObjective && !(scanningObj && scanningObj == candidateObject)) {
        // In sight: a ray of up to 10 hits from the camera to the point, its object, its group's
        // members (OBJ_MDFGet class 4), its m_excludedObjects and the player's other puppets left out;
        // every hit's game material one to look through (the game materials' manager's m_LookThrough,
        // 0x102A9000)
        physics::Interface& physicsInterface = *g_physics_Interface;
        physics::QueryParams* queryParams = physicsInterface.queryParamsNew();  // 0x1003C1C0
        physics::Ray* ray = physicsInterface.rayNew();
        const Gear::Vec3 rayDelta{pos.x - camera.x, pos.y - camera.y, pos.z - camera.z};

        ray->set(&camera, &rayDelta);
        queryParams->ignoreObject(candidateObject);

        // (Its group's members, OBJ_MDFGet class 4 with GRP_ObjGetCount / GRP_ObjGetByRank (526 / 525),
        // those not dying: [I] the group natives aren't implemented, docs/deviations.md T90)
        // (the loot callback's parts, then m_excludedObjects)
        for (OBJ* part : lootParts) {
            if (part) queryParams->ignoreObject(part);
        }

        if (pickable) {
            for (u32 key : pickable->excludedObjects()) {
                if (OBJ* excluded = key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr)
                    queryParams->ignoreObject(excluded);
            }
        }

        if (player_ && player_->actor) {
            if (Puppet* actorPuppet = player_->actor->puppet()) {
                for (int kind : {kPuppetKindFirstPerson, kPuppetKindThirdPerson}) {
                    if (Puppet* otherPuppet = actorPuppet->puppetOfKind(kind); otherPuppet && otherPuppet->object)
                        queryParams->ignoreObject(otherPuppet->object);
                }
            }
        }

        physics::World* world = physicsInterface.worldGet(0);
        ray->commit();

        queryParams->commit();
        physics::Result* result =
            physicsInterface.castRayWorld(0, world, ray, kSightRayMaxHits, queryParams);  // vt+0x84
        physicsInterface.queriesRun(0);                                                    // vt+0xFC(0)
        rays_++;
        bool visible = true;
        const GMatManager* materials = GMatManager::instance();
        for (i32 i = 0; result && i < result->countGet(); i++) {
            const physics::CastHit* hit = result->hitGet(i);
            if (hit && materials && materials->lookThrough(hit->gameMaterialGet())) continue;
            visible = false;
            break;
        }

        if (result) physicsInterface.resultRelease(result);
        physicsInterface.queryParamsRelease(queryParams);
        physicsInterface.rayRelease(ray);
        if (!visible) return false;
    }

    Gear::Vec3 tagPoint;
    ai.CAM_View3Dto2D(0, &pos, &tagPoint);
    if (tagPoint.z < 0.0f) return false;

    // (A zombie analysed with a virucide gland (m_ZombieVirucideGland): its marker, +0x3B4: [I] the
    // virucide isn't mirrored)
    // Its tag on the HUD (player 4): scanTag_<n>, made with AddScanTagEvent when there are too few,
    // shown at full alpha and scale, at the point, with its frame (0x101D5BD0)
    const i32 frame = tagFrame(minimap_, candidateObject, pickable);
    tagsUsed_++;
    if (tags_.size() < tagsUsed_) {
        const std::string name = "scanTag_" + std::to_string(tags_.size());
        if (g_FIRe_FIRe_Interface) {
            const char* arg = name.c_str();
            g_FIRe_FIRe_Interface->eventCall(kGamePadHudPlayer, "AddScanTagEvent", 1, &arg);
        }

        auto newTag = std::make_unique<HudElement>(name, i32(kGamePadHudPlayer));
        newTag->elementCreate();  // vt+0x14
        newTag->visibleSet(true);
        newTag->alphaSetIfChanged(1.0f);
        newTag->scaleSet(1.0f, 1.0f);  // vt+8
        tags_.push_back(std::move(newTag));
    }

    HudElement& tag = *tags_[tagsUsed_ - 1];
    tag.positionSetRatio(tagPoint.x, tagPoint.y, 2, true);  // 0x10125570
    if (tag.frame() != frame || (tag.flags() & 4)) {
        tag.frameSet(frame);
        tag.flagsSet((tag.flags() & ~4u) | 8u);
    }

    tag.update(dt);  // vt+0x10
    if (!circle) return false;
    if (0.0f < tagPoint.x && tagPoint.x < 1.0f && 0.0f < tagPoint.y && tagPoint.y < 1.0f) (*inCircle)++;

    // The focus (0x101D978A): while one is being scanned, that one at the distance 0 (the others aren't
    // in the circle then), else one nearer the centre than the best so far (+0x38C); while none is, the
    // focus again at its own distance, else one nearer the centre than the best so far. So once a scan
    // is over, a pickable nearer the centre than the focus takes it
    f32 best = screen;
    bool choose = false;
    if (scanningObj) {
        if (scanningObj == candidateObject) {
            best = 0.0f;
            choose = true;
        } else {
            choose = screen < bestScreen_;
        }
    } else if (focusObj && focusObj == candidateObject) {
        choose = true;
    } else {
        choose = screen < bestScreen_;
    }

    if (choose) {
        bestScreen_ = best;
        bestDistance_ = dist2;
        focusSet({ai.OBJ_ObjRefGet(candidateObject), pickable});  // 0x101DB380
        focusTested_++;
    }

    return true;
}

}  // namespace Rabbids
