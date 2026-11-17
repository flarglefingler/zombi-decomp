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

// AppAimScan (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   AppAimScan.cpp                   (no class of its own)
//   AppAimScan.cpp            (no class of its own)

namespace Rabbids {

// rabbids::APPAim's scan (mode 3, 0x101DBA40): the candidates, the focus, the scan's progress, its
// analysis and result, and the sounds (docs/gameplay/scanner.md 4).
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
    Gear::Vec3 camera;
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
        const Gear::Vec3 player = player_->actor ? player_->actor->object->posGet() : Gear::Vec3{};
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
            Gear::Vec3 pos{};  // (0x50's starts at zero)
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

            const Gear::Vec3 d{pos.x - player.x, pos.y - player.y, pos.z - player.z};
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
            Gear::Vec3 stick;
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

// rabbids::APPAim's test of a scanner candidate (0x101D8B20) and its tag (0x101D5BD0;
// docs/gameplay/scanner.md 4).
namespace {

constexpr u32 kSpine1 = 0x8F39FA4E;

// 0x101D5BD0: a tag's frame (`minimap` the scanner's cached application, +0x2A0)
i32 tagFrame(const MiniMap* minimap, OBJ* object, const ScannerPickable* p) {
    if (!object) return 2;
    i32 frame = 1;
    if (!p) return frame;
    const i32 t = p->type();

    // A minimap objective's: 0x16 off the minimap's floor (0x101EBAA0(object, 0)), else 0x15
    if (t == ScannerPickable::kMiniMapObjective) return minimap && !minimap->shownOnFloor(object, 0) ? 0x16 : 0x15;
    if (p->scanKnown()) {
        if (APPAim::blockerType(t)) return t == ScannerPickable::kDoor ? 0x12 : 0xA;
        if (t == 0x21) return 0xC;
        if (APPAim::containerType(t)) return 5;
        if (APPAim::itemType(t)) return 3;
        switch (t) {
            case ScannerPickable::kZombie: {
                // The object's puppet's actor (0x10140E70, +0xBC): a previous survivor's zombie (+0xE7A)
                // 7; with something in its loot callback (+0xE5C's vt+0x58) 6; else 4
                const Puppet* zp = instanceOf<Puppet>(object);
                const BunnyActor* a = zp ? dynamic_cast<const BunnyActor*>(zp->entity()) : nullptr;
                if (a && a->playerZombie()) return 7;
                if (!a || !a->loot() || a->loot()->entryCount() < 1) return 4;

                return 6;
            }
            case ScannerPickable::kLoot:
                return 0xB;  // ([I] the loot's 0x1017F750: 0xD)
            case ScannerPickable::kCctvHub:
                return 8;
            case ScannerPickable::kCctvHubAnalysed:
                return 9;
            case 0x4B:
            case 0x4D:
                return 0xF;
            case 0x4C: {
                // 0x101DB2B0: the DRC manager's application 24 (0x102AABF0(0x18)), the macro map's
                // current place's sewer flag (0x102141B0): 0x10 with it, else 0x11
                const DRCManager* drc = DRCManager::instance();
                const APPMacroMap* map = drc ? drc->macroMap() : nullptr;

                return map && map->currentPlaceSewer() ? 0x10 : 0x11;
            }
            case 0x4E:
                return 0x13;
            case ScannerPickable::kDestructible:
                return 0x14;
            default:
                return 2;
        }
    }

    if (t == 0x4B || t == ScannerPickable::kLoot || t == 0x4D) frame = 0xE;
    return frame;
}

}  // namespace

bool APPAim::targetTest(f32 dt, const Target& c, const Gear::Vec3& camera, const Gear::Vec3& player, u32* inCircle) {
    // 0x101D8B20
#pragma clang fp contract(off)
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The three references it resolves first, in this order: the one being scanned (+0x328), the focus
    // (+0x370) and the decreasing one (+0x330, only released). The one being scanned is the one the test
    // favours (its range and circle with their hysteresis, no sight ray, the focus kept), not the focus
    OBJ* scanningObj = scanning_.object();
    OBJ* focusObj = focus_.object();
    OBJ* obj = c.object();

    if (!obj) return false;

    // Rendered, or its custom bit 2
    if (ai.OBJ_IsRender(obj) == 0 && (ai.OBJ_CustomBitsGet(obj) & 2) == 0) return false;
    f32 range = m_scannerDistanceDetection;
    if (scanningObj && scanningObj == obj) range = m_scannerDistanceHysteresis + range;
    f32 range2 = range * range;
    ScannerPickable* p = c.pickable;
    const i32 type = p ? p->type() : 0;
    const MiniMap_Objective* objective = nullptr;

    if (type == ScannerPickable::kMiniMapObjective) {
        // An objective: its marker applied (its object's vt+0x68) and not left out by the lost items
        // (the save manager's +0xBF8 with the missions' +0x26: 0x101BCE00 / 0x102E6C50 / 0x102E6B40)
        objective = instanceOf<MiniMap_Objective>(obj);  // 0x1001AFB0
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
    Puppet* zombiePuppet = instanceOf<Puppet>(obj);
    const bool zombie = zombiePuppet && p && type == ScannerPickable::kZombie;  // (+0xE)

    if (!zombie) {
        pos = p ? p->point(false, player) : obj->posGet();
        if (const auto* animal = instanceOf<GPE_Raven>(obj)) pos = animal->scanPoint();
        if (p && p->overrideMinDistance()) range2 = p->minDistance() * p->minDistance();
        if (const AI_InteractiveObjectCallback* l = instanceOf<AI_InteractiveObjectCallback>(obj))
            l->partObjectsGet(lootParts);
    } else {
        Gear::Mat4 m;
        zombiePuppet->boneMatrixGet(kSpine1, &m);
        pos = {m.m[12] + m.m[0] * 0.2f, m.m[13] + m.m[1] * 0.2f, m.m[14] + m.m[2] * 0.2f};
    }

    // Its scan's duration (+0x288)
    progressDuration_ = scanDuration(p);

    // On screen: its distance from the centre; within the validation circle (+0x14C, + its hysteresis
    // for the one being scanned), unless another is being scanned
    Gear::Vec3 s;
    ai.CAM_View3Dto2D(0, &pos, &s);
    const f32 sy = s.y - 0.5f, sx = s.x - 0.5f;
    const bool behind = s.z < 0.0f;
    const f32 screen = std::sqrt(sy * sy + sx * sx);
    f32 radius = m_targetValidationDistanceMin2D;

    if (scanningObj && scanningObj == obj) radius = m_targetValidationDistanceMin2DHysteresis + radius;
    bool circle = false;
    if (screen < radius) circle = !scanningObj || scanningObj == obj;

    // In reach: within the range (an objective's: outside its circle's radius − 1 for icon 1, else always)
    const Gear::Vec3 d{pos.x - player.x, pos.y - player.y, pos.z - player.z};
    const f32 dist2 = d.y * d.y + d.x * d.x + d.z * d.z;
    if (type != ScannerPickable::kMiniMapObjective) {
        if (range2 < dist2 || dist2 == range2) return false;
    } else {
        if (!objective) return false;
        if (objective->icon() == 1) {
            const f32 r = objective->circleRadius() - 1.0f;
            const f32 r2 = r * r;
            if (dist2 < r2 || dist2 == r2) return false;
        }
    }

    if (behind) return false;
    if (type != ScannerPickable::kMiniMapObjective && !(scanningObj && scanningObj == obj)) {
        // In sight: a ray of up to 10 hits from the camera to the point, its object, its group's
        // members (OBJ_MDFGet class 4), its m_excludedObjects and the player's other puppets left out;
        // every hit's game material one to look through (the game materials' manager's m_LookThrough,
        // 0x102A9000)
        physics::Interface& phys = *g_physics_Interface;
        physics::QueryParams* q = phys.queryParamsNew();  // 0x1003C1C0
        physics::Ray* r = phys.rayNew();
        const Gear::Vec3 delta{pos.x - camera.x, pos.y - camera.y, pos.z - camera.z};

        r->set(&camera, &delta);
        q->ignoreObject(obj);

        // (Its group's members, OBJ_MDFGet class 4 with GRP_ObjGetCount / GRP_ObjGetByRank (526 / 525),
        // those not dying: [I] the group natives aren't implemented, docs/deviations.md T90)
        // (the loot callback's parts, then m_excludedObjects)
        for (OBJ* e : lootParts)
            if (e) q->ignoreObject(e);
        if (p)
            for (u32 key : p->excludedObjects())
                if (OBJ* e = key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr) q->ignoreObject(e);
        if (player_ && player_->actor)
            if (Puppet* pp = player_->actor->puppet())
                for (int kind : {1, 2})
                    if (Puppet* k = pp->puppetOfKind(kind); k && k->object) q->ignoreObject(k->object);
        physics::World* w = phys.worldGet(0);
        r->commit();

        q->commit();
        physics::Result* res = phys.castRayWorld(0, w, r, 10, q);  // vt+0x84
        phys.queriesRun(0);                                          // vt+0xFC(0)
        rays_++;
        bool visible = true;
        const GMatManager* gm = GMatManager::instance();
        for (i32 i = 0; res && i < res->countGet(); i++) {
            const physics::CastHit* h = res->hitGet(i);
            if (h && gm && gm->lookThrough(h->gameMaterialGet())) continue;
            visible = false;
            break;
        }

        if (res) phys.resultRelease(res);
        phys.queryParamsRelease(q);
        phys.rayRelease(r);
        if (!visible) return false;
    }

    Gear::Vec3 s2;
    ai.CAM_View3Dto2D(0, &pos, &s2);
    if (s2.z < 0.0f) return false;

    // (A zombie analysed with a virucide gland (m_ZombieVirucideGland): its marker, +0x3B4: [I] the
    // virucide isn't mirrored)
    // Its tag on the HUD (player 4): scanTag_<n>, made with AddScanTagEvent when there are too few,
    // shown at full alpha and scale, at the point, with its frame (0x101D5BD0)
    const i32 frame = tagFrame(minimap_, obj, p);
    tagsUsed_++;
    if (tags_.size() < tagsUsed_) {
        const std::string name = "scanTag_" + std::to_string(tags_.size());
        if (g_FIRe_FIRe_Interface) {
            const char* arg = name.c_str();
            g_FIRe_FIRe_Interface->eventCall(4, "AddScanTagEvent", 1, &arg);
        }

        auto tag = std::make_unique<HudElement>(name, 4);
        tag->elementCreate();  // vt+0x14
        tag->visibleSet(true);
        tag->alphaSetIfChanged(1.0f);
        tag->scaleSet(1.0f, 1.0f);  // vt+8
        tags_.push_back(std::move(tag));
    }

    HudElement& tag = *tags_[tagsUsed_ - 1];
    tag.positionSetRatio(s2.x, s2.y, 2, true);  // 0x10125570
    if (tag.frame() != frame || (tag.flags() & 4)) {
        tag.frameSet(frame);
        tag.flagsSet((tag.flags() & ~4u) | 8u);
    }

    tag.update(dt);  // vt+0x10
    if (!circle) return false;
    if (0.0f < s2.x && s2.x < 1.0f && 0.0f < s2.y && s2.y < 1.0f) (*inCircle)++;

    // The focus (0x101D978A): while one is being scanned, that one at the distance 0 (the others aren't
    // in the circle then), else one nearer the centre than the best so far (+0x38C); while none is, the
    // focus again at its own distance, else one nearer the centre than the best so far. So once a scan
    // is over, a pickable nearer the centre than the focus takes it
    f32 best = screen;
    bool choose = false;
    if (scanningObj) {
        if (scanningObj == obj) {
            best = 0.0f;
            choose = true;
        } else {
            choose = screen < bestScreen_;
        }
    } else if (focusObj && focusObj == obj) {
        choose = true;
    } else {
        choose = screen < bestScreen_;
    }

    if (choose) {
        bestScreen_ = best;
        bestDistance_ = dist2;
        focusSet({ai.OBJ_ObjRefGet(obj), p});  // 0x101DB380
        focusTested_++;
    }

    return true;
}

}  // namespace Rabbids
