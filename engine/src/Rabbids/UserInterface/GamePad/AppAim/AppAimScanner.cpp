#include <cmath>
#include <cstdlib>
#include <cstring>

#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickable.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Bunnies/BunnyActor/BunnyActor.h"
#include "Rabbids/Entity/Entity.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Bunnies/EnemyManager.h"
#include "Rabbids/Puppet/Outfits/Shape_Manager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Puppet/HumanPuppet.h"
#include "Gear/Logging/DebugSwitches.h"

// The scanner of rabbids::APPAim (the GamePad's aim application in mode 3, the Prepper pad): the pad level that
// decides what it detects and analyses (levelsUpdate), the type lists of the scanner pickables (blocker, container,
// item), whether a pickable is analysable or already scanned over, the focus, the activation and the look (the
// worlds' blue modifiers, the blue light, the torch), and the opening and closing of the mode (the zombies lit green,
// the pickups' highlight). The scan itself is AppAimScan.cpp and the HUD is AppAimScannerHud.cpp.
// Was: app_aim_scanner.cpp.
// Docs: docs/gameplay/scanner.md 3, 4.

namespace Rabbids {

namespace {

// The pad levels (the game player 0's Prepper pad level, 0x1019A070) above which each thing works (0x101DCFF0): a
// level of at most the constant has not got it yet
constexpr i32 kLastLevelWithoutScanner = 1;          // the scanner, the detection, the CCTV and blockers' analysis
constexpr i32 kLastLevelWithoutPickupAnalysis = 2;   // the pickups' and zombies' analysis
constexpr i32 kLastLevelWithoutMessageAnalysis = 3;  // the messages' analysis
constexpr i32 kLastLevelWithoutDoorHacking = 4;      // the door hacking device, and the high range class
constexpr i32 kFirstMediumRangeLevel = 3;            // the medium range class from this level

// The range classes (+0x39C, levelClass_): 0 up to level 1, 1 at 2, 2 at 3 and 4, 3 above
constexpr i32 kRangeClassNone = 0;
constexpr i32 kRangeClassShort = 1;
constexpr i32 kRangeClassMedium = 2;
constexpr i32 kRangeClassHigh = 3;

// The scanner pickable types (m_type) that the type lists and the analysis name by number (docs/gameplay/scanner.md
// 2); the others have an enumerator in ScannerPickable::Type
constexpr i32 kUnanalysedItemType = 0x57;    // [I] an item type the pad never analyses (0x101D8A10 returns false)
constexpr i32 kPickupTypeSingle = 0xF;       // [I] an item type of its own, before the ammunition and weapons' range
constexpr i32 kPickupTypeRangeFirst = 0x22;  // the pickups' range: ammunition 0x22..0x28, weapons 0x29..0x2F, ...
constexpr i32 kPickupTypeRangeLast = 0x34;

// The look's worlds' post-process modifiers, class 0x28 (0x101D8640, 0x101D88C0): 0xCB the ordinary view's, 0xCC the
// scanner's (the look on sets 0xCB off and 0xCC on, the look off the other way round)
constexpr i32 kLookModifierClass = 0x28;
constexpr i32 kLookOrdinaryModifier = 0xCB;
constexpr i32 kLookScannerModifier = 0xCC;

// The DRC manager's events (+0x6E0, eventSet) of the look: shown (0x400000) and hidden (0x800000)
constexpr u32 kScannerShownEvent = 0x400000u;
constexpr u32 kScannerHiddenEvent = 0x800000u;

// The blue light's offset from the pad's model along its Z: 3 cm (0x101D8520)
constexpr f32 kBlueLightAlongZ = 0.03f;

// The sound helper (0x10039F00): the ambient is the kit's item 1, played with the untracked flags (-1, 0)
constexpr i32 kAmbientSoundItem = 1;
constexpr i64 kNoFlags = i64(0xFFFFFFFFu);

// The scanner's HUD info lines (displayLootEvent, +0x340..+0x343): four, all cleared with the focus
constexpr i32 kInfoLineCount = 4;

// The focus's resets (the activation): no focus has a distance² of 1e6 and a distance from the screen's centre of
// 99.9 (0x42C7CCCD)
constexpr f32 kNoFocusDistance = 1e6f;
constexpr f32 kNoFocusScreenDistance = 99.9f;

// The enemy manager's m_type of the zombies (0x10291E90), and the three lists the opening and the close walk as
// one: the alive ones (0x10291E90), the dead (0x10291550) and the cadavers (0x10291480)
constexpr i32 kZombieEnemyType = 9;
constexpr i32 kListAlive = 0;
constexpr i32 kListDead = 1;
constexpr i32 kListCadaver = 2;

// A zombie carrier lit green: its Shape_Manager's channels 0x20 (the Virucide layer), 0x21 (the head's) and 0x1F (the
// Scanner layer), in every region (0x1027B550(..., on, 0x7F); docs/gameplay/scanner.md 4.1)
constexpr i32 kVirucideChannel = 0x20;
constexpr i32 kVirucideHeadChannel = 0x21;
constexpr i32 kScannerChannel = 0x1F;
constexpr u32 kAllRegions = 0x7F;

// The scanner's tools events (scannerLog's first argument; Host/Tools/Play/player.cpp prints them)
constexpr i32 kLogFocus = 3;          // a pickable focused: its type and its state
constexpr i32 kLogVirucideLit = 7;    // a carrier lit green (the opening)
constexpr i32 kLogCloseCleared = 9;   // a zombie's Virucide channels cleared by the close
constexpr i32 kLogCloseLeftLit = 10;  // a zombie's Virucide channels left lit by the close (the DLL's close)
constexpr i32 kLogOpeningLit = 11;    // a zombie's Virucide channels lit by the opening, with its list

// A zombie's list in the opening's and the close's walk (the three lists appended into one)
i32 zombieListOf(size_t index, size_t aliveCount, size_t deadEnd) {
    if (index < aliveCount) return kListAlive;
    if (index < deadEnd) return kListDead;

    return kListCadaver;
}

}  // namespace

// rabbids::APPAim's scanner (mode 3): its levels, its activation, its look, its opening and closing,
// the focus (docs/gameplay/scanner.md 3).
OBJ* APPAim::Target::object() const { return ref ? g_AIFunctionTable->SCR_ObjRefResolve(ref) : nullptr; }

void APPAim::levelsUpdate() {
    // 0x101DCFF0
    const PlayerManager* playerManager = PlayerManager::instance();
    const Player* gamePlayer = playerManager ? playerManager->player(0) : nullptr;  // 0x102DBCF0(0)
    const i32 level = gamePlayer ? gamePlayer->drcLevel : 0;                        // 0x1019A070

    m_analysePickUpAndContainers = kLastLevelWithoutPickupAnalysis < level;
    m_analyseZombies = kLastLevelWithoutPickupAnalysis < level;
    m_analyseMessages = kLastLevelWithoutMessageAnalysis < level;
    m_DRCUpgradeLevel = level;

    const bool scannerLevelReached = kLastLevelWithoutScanner < level;
    m_ScannerEnabled = m_detectCCTV = m_analyseCCTV = m_detectBlockers = scannerLevelReached;
    m_analyseBlockers = m_detectPickUpAndContainers = m_detectZombies = m_detectMessages = scannerLevelReached;
    m_DoorHackingDevice = kLastLevelWithoutDoorHacking < level;

    if (kLastLevelWithoutDoorHacking < level) {
        levelClass_ = kRangeClassHigh;
        m_scannerDistanceDetection = rangeHigh_;
    } else if (level < kFirstMediumRangeLevel) {
        levelClass_ = kLastLevelWithoutScanner < level ? kRangeClassShort : kRangeClassNone;
        m_scannerDistanceDetection = kLastLevelWithoutScanner < level ? m_ScannerRange : 0.0f;
    } else {
        levelClass_ = kRangeClassMedium;
        m_scannerDistanceDetection = rangeMedium_;
    }
}

bool APPAim::containerType(i32 type) {
    // 0x101DA4B0
    switch (type) {
        case ScannerPickable::kContainerMilitaryBox:
        case ScannerPickable::kContainerSuitcase:
        case ScannerPickable::kContainerMedicalBox:
        case ScannerPickable::kContainerLootType3:
        case ScannerPickable::kContainerLootType13:
        case ScannerPickable::kContainerTrash:
        case ScannerPickable::kContainerLootType1:
        case ScannerPickable::kContainerChest:
        case ScannerPickable::kLostItemsBag:
        case ScannerPickable::kContainerLocker:
        case ScannerPickable::kContainerLootType12:
            return true;
        default:
            return false;
    }
}

bool APPAim::itemType(i32 type) {
    // 0x101DA530
    if (type == kPickupTypeSingle || (kPickupTypeRangeFirst <= type && type <= kPickupTypeRangeLast)) return true;

    // The pickups' other types, by number: the DLL's list (the doc's table of 0x101E08D0 names the ranges, not each
    // type)
    switch (type) {
        case 2:
        case 3:
        case 4:
        case 10:
        case 0x11:
        case 0x13:
        case 0x15:
        case 0x17:
        case 0x19:
        case 0x1F:
        case 0x20:
        case 0x38:
        case 0x3A:
        case 0x3B:
        case 0x3C:
        case 0x3D:
        case 0x3E:
        case 0x3F:
        case 0x40:
        case 0x41:
        case 0x42:
        case 0x43:
        case 0x44:
        case 0x45:
        case 0x46:
        case 0x47:
        case 0x48:
        case 0x4A:
        case 0x4F:
        case 0x51:
        case 0x54:
        case kUnanalysedItemType:
            return true;
        default:
            return false;
    }
}

bool APPAim::blockerType(i32 type) {
    // 0x101DA430
    switch (type) {
        case ScannerPickable::kC4Wall:
        case ScannerPickable::kDoorDigicode:
        case ScannerPickable::kDoorCardLock:
        case ScannerPickable::kDoorKeyCard:
        case ScannerPickable::kDoorCardCode:
        case ScannerPickable::kDoorPadlock:
        case ScannerPickable::kDoor:
        case ScannerPickable::kDoorCommode:
        case ScannerPickable::kDoorBar:
        case ScannerPickable::kDoorBarricade:
        case ScannerPickable::kDoorHack:
        case ScannerPickable::kDoorKeyCardQuest:
            return true;
        default:
            return false;
    }
}

bool APPAim::doorHackingDevice(const ScannerPickable* pickable) const {
    // 0x101DB2D0
    if (!m_DoorHackingDevice) return false;

    return (pickable && (pickable->type() == ScannerPickable::kDoorCardLock ||
                         pickable->type() == ScannerPickable::kDoorCardCode)) ||
           deviceScan_;
}

f32 APPAim::scanDuration(const ScannerPickable* pickable) const {
    // 0x101DAFF0: an m_ScanDuration of 0 or more gives 1 (fld1), not the duration (docs/known-bugs.md
    // #117)
    if (m_DoorHackingDevice && ((pickable && (pickable->type() == ScannerPickable::kDoorCardLock ||
                                              pickable->type() == ScannerPickable::kDoorCardCode)) ||
                                deviceScan_))
        return m_DoorHacking_Duration;
    if (pickable && 0.0f <= pickable->scanDuration()) return 1.0f;

    return m_targetScanDurationDefault;
}

bool APPAim::analysable(i32 type) {
    // 0x101D8A10
    levelsUpdate();
    if (!m_ScannerEnabled) return false;
    if (blockerType(type)) return m_analyseBlockers;

    switch (type) {
        case ScannerPickable::kZombie:
            return m_analyseZombies;
        case ScannerPickable::kLoot:
        case ScannerPickable::kDeeCypher:
        case ScannerPickable::kHiddenUntilKnown:
            return m_detectMessages;  // (+0x192)
        case ScannerPickable::kCctvHub:
        case ScannerPickable::kCctvHubAnalysed:
            return m_analyseCCTV;
        case ScannerPickable::kMessage:
            return m_analyseMessages;
        case ScannerPickable::kMiniMapObjective:
            return true;
        case kUnanalysedItemType:
            return false;
        default:
            return m_analysePickUpAndContainers;
    }
}

bool APPAim::scanOver(const ScannerPickable* pickable) {
    // 0x101D82E0
    if (pickable->type() == ScannerPickable::kMiniMapObjective) return true;
    if (!pickable->scanKnown()) return false;

    const i32 type = pickable->type();
    levelsUpdate();
    if (m_DoorHackingDevice && (type == ScannerPickable::kDoorCardLock || type == ScannerPickable::kDoorCardCode))
        return false;
    if (pickable->analysed()) return true;

    return !analysable(type);
}

void APPAim::focusSet(const Target& target) {
    // 0x101DB380
    if (target.pickable != focus_.pickable) focusClear();

    if (target.pickable && !target.pickable->focused()) {
        scannerLog(kLogFocus, target.pickable->object, target.pickable->type(), target.pickable->state());  // (tools)
        target.pickable->focusedSet(true);
        if (scanOver(target.pickable)) focusOver_ = true;
    }

    focus_ = target;
}

void APPAim::focusClear() {
    // 0x101DB310(0) / 0x101DB380's release (with the pickable changing)
    linesClear(kInfoLineCount);  // 0x101DB180(4)
    if (focus_.pickable) focus_.pickable->focusRelease();  // 0x101E0890
    focusOver_ = false;  // +0x380
    revealTime_ = 0.0f;  // +0x384
    focus_.clear();
    lootState_ = 0;
    deviceScan_ = false;
}

void APPAim::scannerActiveSet(bool on) {
    // 0x101DB490's mode-3 parts. (Not mirrored, GamePad only: the fade of FIRe's player 2 element
    // (0x101DB420) and the touch zone (0x10196AF0 / 0x10196BE0, rectangle 0.78, 0.63 .. 0.92, 0.88 at
    // +0x3BC), which nothing reads: docs/open-traces/a-player-ui.md OT-0271.)
    if (!on) {
        // The ambient and the scan's loop stopped (0x1003A440 on +0x528 and +0x53C), the look off
        if (ambientPlaying_) {
            soundListStop(ambient_);
            ambientPlaying_ = false;
        }

        if (scanPlaying_) {
            soundListStop(scanLoop_);
            scanPlaying_ = false;
        }

        if (scannerShown_) scannerLook(false);  // 0x101D88C0

        return;
    }

    // On: the main puppet out of viewport 0 (0x101D8090, the time on not counted yet)
    sightViews();

    // The ambient (item 1 into +0x528) and the look (0x101D8640), once (+0x55C's 8)
    if (!ambientPlaying_) {
        sounds_.play(ambient_, kAmbientSoundItem, object, 0, false, kNoFlags, -1, -1, 0);  // 0x10039F00
        scannerLook(true);
        ambientPlaying_ = true;
    }

    if (focus_.pickable) focusClear();  // 0x101DB310(0)

    bestDistance_ = kNoFocusDistance;
    bestScreen_ = kNoFocusScreenDistance;  // (0x42C7CCCD)
    previousFocus_.clear();
    scanning_.clear();

    // The DRC manager's elements (0x102AF880 with this one)
    if (manager_) {
        manager_->elementsShow(this);
        manager_->applicationInputClear();  // 0x102AC460: the pending pull and key requests cleared
    }

    scannerShown_ = true;  // +0x3B9 (never cleared: every later close hides the look again)

    // (+0x3C0 cleared) 0x101D83E0(0, 1): the HUD's blue light button hidden
    scannerLightPage(0, true);
    lootState_ = 0;
    deviceScan_ = false;
}

void APPAim::scannerLook(bool on) {
    // 0x101D8640 / 0x101D88C0: the worlds' post-process modifiers of class 0x28, 0xCB off and 0xCC on
    // (the scanner's), or the other way round
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    if (MDF* ordinaryModifier = ai.WOR_MDFGetByID(kLookModifierClass, kLookOrdinaryModifier))
        ai.MDF_ControlApplySet(ordinaryModifier, on ? 0 : 1);
    if (MDF* scannerModifier = ai.WOR_MDFGetByID(kLookModifierClass, kLookScannerModifier))
        ai.MDF_ControlApplySet(scannerModifier, on ? 1 : 0);

    // The blue light (m_BlueLight_Object, ScannerBlueLight.obj: a blue spot and omni) rendered and placed
    // (0x101D8520), or hidden and its matrix the identity (DAT_1035C090); its flares on the pad
    // (VFX_BlueLight_Third(_Flare).obj, resolved by their keys when not held, ai::EngineInterface vt+0x18)
    // rendered or hidden
    if (OBJ* light = blueLight()) {
        ai.OBJ_ControlRenderSet(light, on ? 1 : 0);
        if (on) {
            blueLightPlace();
        } else {
            const Gear::Mat4 identity;
            light->matrixSetM44(&identity);  // (vt+0x40)
        }
    }

    for (u32 flareKey : {kBlueFlare, kBlueFlare2}) {
        if (OBJ* flare = blueFlare(flareKey)) ai.OBJ_ControlRenderSet(flare, on ? 1 : 0);
    }

    // (+0x320 cleared)
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    if (on) {
        // The torch's state kept (+0x950 into +0x3C1) and the torch off (0x100E2470(0, 0, 1))
        torchWasOn_ = actor && actor->flashLightOn();
        if (actor) actor->flashLightSetOn(false, false);
    } else if (actor) {
        actor->flashLightSetOn(torchWasOn_, false);  // 0x100E2470(+0x3C1, 0, 0)
    }

    if (manager_) manager_->eventSet(on ? kScannerShownEvent : kScannerHiddenEvent);
}

void APPAim::remoteLoopStart(SoundInstanceList& list, OBJ* follow) {
    sounds_.play(list, kAmbientSoundItem, follow, 0, false, kNoFlags, -1, -1, 0);
}

OBJ* APPAim::blueLight() const {
    // (+0x168's object, the kit's the world runs)
    return m_BlueLight_Object && g_ai_EngineInterface ? g_ai_EngineInterface->kitObjectGet(m_BlueLight_Object)
                                                      : nullptr;
}

OBJ* APPAim::blueFlare(u32 key) { return g_ai_EngineInterface ? g_ai_EngineInterface->kitObjectGet(key) : nullptr; }

void APPAim::blueLightPlace() {
    // 0x101D8520
#pragma clang fp contract(off)
    OBJ* light = blueLight();
    OBJ* model = scannerObject();  // (+0x140, which the DLL takes as there)
    if (!light || !model || !object) return;

    Gear::Mat4 padMatrix, lightMatrix;
    model->matrixGetM44(&padMatrix);  // vt+0x3C
    object->matrixGetM44(&lightMatrix);
    const Gear::Vec3 padZ = model->bankingGet();  // vt+0x34

    // The matrix's translation row (elements 12, 13, 14) is the pad's position plus 3 cm along its Z
    lightMatrix.m[12] = padMatrix.m[12] + padZ.x * kBlueLightAlongZ;
    lightMatrix.m[13] = padMatrix.m[13] + padZ.y * kBlueLightAlongZ;
    lightMatrix.m[14] = padMatrix.m[14] + padZ.z * kBlueLightAlongZ;
    light->matrixSetM44(&lightMatrix);  // (OBJ_MatrixSetM44, the object's vt+0x40)
}

void APPAim::scannerOpening() {
    // 0x101D6CF0's mode-3 part, then its common end
    sightViews();  // 0x101D8090
    scanning_.clear();
    if (focus_.pickable) focusClear();  // 0x101DB310(0)

    // (The GamePad's touch zone 0x10196AF0: [I] not mirrored)
    openingZoom_ = m_ScannerFocal;  // +0x2B8 = m_ScannerFocal (+0xEC)
    viewOpen();  // the common part

    // The object's CAM_BaseCamera (0x1001AE70) in the game player's camera slot 1 with that zoom, and
    // the views laid out (0x102DF440)
    camera_ = instanceOf<CAM_BaseCamera>(object);
    if (player_) {
        player_->cameraSet(1, camera_);
        if (player_->cameras[1]) player_->cameras[1]->zoom = openingZoom_;
    }

    if (ViewportManager* views = ViewportManager::instance()) views->layout();

    // After vt+0x98 in the original: the candidates emptied; the zombies alive (the enemy manager's
    // m_type 9, 0x10291E90), dead (0x10291550) and cadavers (0x10291480) that carry the virucide (their
    // body puppet's actor, 0x100974D0) lit green: their body's Shape_Manager (0x100717C0) channels
    // 0x20 (Virucide) and 0x21 (the head's) on in every region (0x1027B550(…, 1, 0x7F)); each of the
    // game manager's pickables that's a pickup with its highlight's third group on (0x10169C50)
    candidates_.clear();
    if (const EnemyManager* enemies = EnemyManager::instance()) {
        std::vector<Entity*> zombies;
        enemies->entitiesOfType(kZombieEnemyType, zombies);
        const size_t aliveCount = zombies.size();
        enemies->deadActorsAppend(zombies);
        const size_t deadEnd = zombies.size();
        enemies->cadaverActorsAppend(zombies);

        for (size_t i = 0; i < zombies.size(); i++) {
            Entity* zombie = zombies[i];
            Puppet* body = zombie->puppet() ? zombie->puppet()->puppetOfKind(0) : nullptr;  // +0xBC vt+0x94(0)
            Shape_Manager* shapes = body && body->object ? instanceOf<Shape_Manager>(body->object) : nullptr;

            if (!shapes) continue;

            const BunnyActor* carrier = dynamic_cast<const BunnyActor*>(body->entity());  // the body's +0xBC
            if (carrier && carrier->virucide()) {
                shapes->channelSet(kVirucideChannel, true, kAllRegions);
                shapes->channelSet(kVirucideHeadChannel, true, kAllRegions);
                scannerLog(kLogVirucideLit, carrier->object, 0);  // (tools)
                scannerLog(kLogOpeningLit, carrier->object, zombieListOf(i, aliveCount, deadEnd));  // (tools: its list)
            }
        }
    }

    if (const GameManager* gameManager = GameManager::instance()) {
        for (OBJRef* reference : gameManager->scannables()) {
            if (OBJ* scannable = g_AIFunctionTable->SCR_ObjRefResolve(reference)) {
                if (PickableObject* pickup = instanceOf<PickableObject>(scannable))
                    pickup->display(pickup->shown34(), pickup->shown33(), true);
            }
        }
    }
}

void APPAim::scannerClosing() {
    // 0x101D74B0's end: the DRC manager's 0x800000 once the scanner was shown (+0x3B9; +0x3B8 its copy)
    if (scannerShown_ && manager_) manager_->eventSet(kScannerHiddenEvent);

    // Its mode-3 part
    display(false, 1, nullptr, 1);  // 0x101D9960(0, 1, 0, −1, 1)

    // (the HUD part's +0x14 element hidden: [I] its element isn't made here)
    // The zombies alive (m_type 9, 0x10291E90; not the dead nor the cadavers, which keep their green)
    // with their body's Shape_Manager: channels 0x20, 0x1F (Scanner) and 0x21 off
    if (const EnemyManager* enemies = EnemyManager::instance()) {
        std::vector<Entity*> zombies;
        enemies->entitiesOfType(kZombieEnemyType, zombies);
        const size_t aliveCount = zombies.size();

        // Deviation 12: clear the same corpse channels opening enabled. Visible retail parity
        // remains open (#216); this switch restores the DLL's live-list-only close exactly.
        const char* pcCorpses = Gear::switchGet("ZD_PC_SCANNER_CORPSES");
        const bool dllCloseOnly = pcCorpses && std::strcmp(pcCorpses, "1") == 0;
        enemies->deadActorsAppend(zombies);
        const size_t deadEnd = zombies.size();
        enemies->cadaverActorsAppend(zombies);

        for (size_t i = 0; i < zombies.size(); i++) {
            Entity* zombie = zombies[i];
            Puppet* body = zombie->puppet() ? zombie->puppet()->puppetOfKind(0) : nullptr;
            if (Shape_Manager* shapes = body && body->object ? instanceOf<Shape_Manager>(body->object) : nullptr) {
                // (tools: which list the zombie came from, and whether its Virucide channel was on)
                const i32 list = zombieListOf(i, aliveCount, deadEnd);
                const bool lit = shapes->channelOn(kVirucideChannel) || shapes->channelOn(kVirucideHeadChannel);

                // the DLL's loop is the live list (0x101D74B0)
                const bool cleared = list == kListAlive || !dllCloseOnly;

                if (lit) scannerLog(cleared ? kLogCloseCleared : kLogCloseLeftLit, zombie->object, list);
                if (!cleared) continue;

                shapes->channelSet(kVirucideChannel, false, kAllRegions);
                shapes->channelSet(kScannerChannel, false, kAllRegions);
                shapes->channelSet(kVirucideHeadChannel, false, kAllRegions);
            }
        }
    }

    const GameManager* gameManager = GameManager::instance();
    if (gameManager) {
        for (OBJRef* reference : gameManager->scannables()) {
            if (OBJ* scannable = g_AIFunctionTable->SCR_ObjRefResolve(reference)) {
                if (PickableObject* pickup = instanceOf<PickableObject>(scannable))
                    pickup->display(pickup->shown34(), pickup->shown33(), false);
            }
        }
    }

    scanning_.clear();
    if (focus_.pickable) focusClear();

    // The scanned pickables that aren't persistent retired (+0xC3)
    if (gameManager) {
        for (OBJRef* reference : gameManager->scannables()) {
            if (OBJ* scannable = g_AIFunctionTable->SCR_ObjRefResolve(reference)) {
                if (ScannerPickable* scanned = instanceOf<ScannerPickable>(scannable)) {
                    if (scanned->scanKnown() && !scanned->persistant() && !scanned->retired())
                        scanned->retiredSet(true);
                }
            }
        }
    }
}

}  // namespace Rabbids
