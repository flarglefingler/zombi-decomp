#include "Rabbids/UserInterface/GamePad/MiniMap/MiniMap.h"
#include "Rabbids/Camera/BaseCameras.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Gameplay/Scanner/ScannerPickableKinds.h"

// rabbids::MiniMap, the Prepper pad's map of the player's floor (DRC manager application 11): the part of the class
// that is not the sonar, the icons or the places, in this order:
//   - its life: the constructor with its reflected fields, reset / init / start, on and off (activeSet), readiness,
//     the visibility and the pad level (visibleSet, levelRead), the icons forgotten, the touch rectangles, the popup
//     and its per-frame update (docs/gameplay/minimap.md 3);
//   - its camera: above the player looking down, the zoom and the recal (cameraUpdate, 0x101EC570);
//   - its floors: the player's floor and the HUD's floors' indicator (floorsUpdate, 0x101E9990, minimap.md 4.6).
// Was: minimap.cpp, minimap_camera.cpp, minimap_floors.cpp.

namespace Rabbids {

// rabbids::MiniMap's life, its on and off and its update (docs/gameplay/minimap.md 3).
namespace {

// FIRe's player 7 (HUD_MENU_COMMANDER, screen 1): the minimap's elements
constexpr i32 kHudPlayer = 7;

// The minimap's state word (+0x444, listed in MiniMap.h): the bits read here
constexpr u32 kStateClose = 1;               // the camera at the close distance (else the far one)
constexpr u32 kStateZooming = 2;             // zooming between the far and the close distance
constexpr u32 kStateOn = 4;                  // the minimap is on
constexpr u32 kStateCameraPlaced = 8;        // the camera is placed over the player
constexpr u32 kStateSonarRunning = 0x800;    // a sonar is running
constexpr u32 kStateCameraRecal = 0x10000;   // the camera blends back to the player after it was left
constexpr u32 kStateUnknown20000 = 0x20000;  // [I] unknown: the init clears it, nothing else touches it
constexpr u32 kStateIconsDrawn = 0x40000;    // the icons drawn (the minimap current or the inventory shown)
constexpr u32 kStateMinimapCurrent = 0x80000;  // the minimap is the current application
constexpr u32 kStateTrustEnabled = 0x100000;   // [I] the trust question's rectangles set (touchRectsReset)

// The game flow's flags (GF+0x84) the update reads that GameFlow.h doesn't name: bit 0, a session is running (the
// flow in play); and FIRe's players on while a video plays (6 and 9)
constexpr u32 kGameFlagInSession = 0x1;
constexpr u32 kFirePlayersVideo = 0x240;

// The pad's levels (m_DRCUpgradeLevel): below this one the sonar is manual, from it the automatic one
constexpr i32 kUpgradeLevelAutomatic = 3;

// The touch zones of the minimap on (0x10196AF0): (0.87, 0.8)-(1, 1), the bottom right corner, and (0.35, 0)-(0.65,
// 0.15), the top centre
constexpr f32 kZone1Left = 0.87f;
constexpr f32 kZone1Top = 0.8f;
constexpr f32 kZone1Right = 1.0f;
constexpr f32 kZone1Bottom = 1.0f;
constexpr f32 kZone2Left = 0.35f;
constexpr f32 kZone2Top = 0.0f;
constexpr f32 kZone2Right = 0.65f;
constexpr f32 kZone2Bottom = 0.15f;

// The trust question's rectangles (0x101EB830), as ratios of the screen: its prompt's place and how far its text
// stands above it, the three buttons' places (one row) and their size
constexpr f32 kTrustPromptX = 0.7f;
constexpr f32 kTrustPromptY = 0.65f;
constexpr f32 kTrustTextRise = 0.1f;
constexpr f32 kTrustButtonY = 0.9f;
constexpr f32 kTrustButton0X = 0.65f;
constexpr f32 kTrustButton1X = 0.75f;
constexpr f32 kTrustButton2X = 0.85f;
constexpr f32 kTrustButtonSize = 0.08f;

// The worlds' MiniMap.rdp (WOR_MDFGetByID): the render parameters' modifier type and its ID
constexpr i64 kRenderParamsType = 0x28;
constexpr i64 kMiniMapRenderParamsId = 0x76;

// The icons and the places are updated once the application has been on this long (seconds)
constexpr f32 kIconsDelay = 0.1f;

// The popup's blanked values (DisplayPopUpMinimapEvent's empty texts, 0x1012A140): the first 0, the others 2
constexpr i32 kBlankPopupValue = 2;

// The tools' log events (minimapLog's first argument, printed by ZOMBI --headless --minimap)
constexpr i32 kLogFloors = 11;
constexpr i32 kLogVisibility = 13;

i32 hasUsedSonar(ai::Model* model, const reflx::MethodParams*) {
    // 0x101E7100 -> 0x101EC230
    const auto* miniMap = dynamic_cast<const MiniMap*>(model);
    return miniMap && miniMap->sonarUsedRecently() ? 1 : 0;
}

reflx::Method miniMapMethods[] = {
    {"Test_HasUsedSonarSinceLessThanOneSecond", 0, 0, &hasUsedSonar},  // 0x101E7100
};

}  // namespace

HudDrc* MiniMap::hudDrc() {
    Hud* hud = gameHud();  // 0x100241F0
    return hud ? hud->drcPart() : nullptr;
}

Gear::Vec3 MiniMap::playerPos() const {
    // 0x1019A150
    return player_ && player_->actor ? player_->actor->object->posGet() : Gear::Vec3{};
}

Gear::Vec3 MiniMap::playerSight() const {
    // 0x1019A180 (vt+0x2C)
    return player_ && player_->actor ? player_->actor->object->sightGet() : Gear::Vec3{};
}

MiniMap::MiniMap(const reflx::View& values) : DRCApplication(values) {
    // 0x101E7130 with the reflected fields (0x101EE9D0)
    Tuning tuning(values, kClassName);
    m_camera = tuning.readKey("m_camera");
    m_cameraDistanceClose = tuning.readFloat("m_cameraDistanceClose");
    m_cameraDistanceFar = tuning.readFloat("m_cameraDistanceFar");
    m_cameraMoveSpeedX = tuning.readFloat("m_cameraMoveSpeedX");
    m_cameraMoveSpeedY = tuning.readFloat("m_cameraMoveSpeedY");
    m_cameraCloseSpeedFactor = tuning.readFloat("m_cameraCloseSpeedFactor");
    m_cameraZoomDuration = tuning.readFloat("m_cameraZoomDuration");
    m_cameraAutoRecalCurve = curveGet(tuning.readKey("m_cameraAutoRecalCurve"));
    m_cameraAutoRecalDuration = tuning.readFloat("m_cameraAutoRecalDuration");
    m_Floor_Delta_Z_max = tuning.readFloat("m_Floor_Delta_Z_max_Zombies");
    zombiesZMin_ = tuning.readFloat("m_Floor_Delta_Z_min_Zombies");
    fakeZMax_ = tuning.readFloat("m_Floor_Delta_Z_max_Fake_Zombies");
    fakeZMin_ = tuning.readFloat("m_Floor_Delta_Z_min_Fake_Zombies");
    objectiveZMax_ = tuning.readFloat("m_Floor_Delta_Z_max_Objective");
    objectiveZMin_ = tuning.readFloat("m_Floor_Delta_Z_min_Objective");
    m_Objective_TV_Arrow_Display_ON = tuning.readBool("m_Objective_TV_Arrow_Display_ON");
    m_Objective_TV_Arrow_Display_Dist = tuning.readFloat("m_Objective_TV_Arrow_Display_Dist");
    m_Objective_TV_Arrow_Display_Z_offset = tuning.readFloat("m_Objective_TV_Arrow_Display_Z_offset");
    otherZMax_ = tuning.readFloat("m_Floor_Delta_Z_max_Other");
    otherZMin_ = tuning.readFloat("m_Floor_Delta_Z_min_Other");
    m_UI_ObjectiveCircleScale = tuning.readFloat("m_UI_ObjectiveCircleScale");
    m_UI_ObjectiveOtherFloorAlpha = tuning.readFloat("m_UI_ObjectiveOtherFloorAlpha");

    m_UI_DangerCircleScale = tuning.readFloat("m_UI_DangerCircleScale");
    m_IconDisplayMode = tuning.readInt("m_IconDisplayMode");
    m_crvNewIconScale = curveGet(tuning.readKey("m_crvNewIconScale"));
    m_sonarDotDisplayDuration = tuning.readFloat("m_sonarDotDisplayDuration");
    m_sonarDotDisplayDuration_MatchCycle = tuning.readBool("m_sonarDotDisplayDuration_MatchCycle");
    m_defaultRadius = tuning.readFloat("m_defaultRadius");
    m_sonarGreenCircleDurationFadingRatio = tuning.readFloat("m_sonarGreenCircleDurationFadingRatio");
    m_sonarSoundZombieAggressiveRadius = tuning.readFloat("m_sonarSoundZombieAggressiveRadius");
    m_sonarAutoReload = tuning.readBool("m_sonarAutoReload");
    m_sonarRadius = tuning.readFloat("m_sonarRadius");
    m_sonarDuration = tuning.readFloat("m_sonarDuration");
    m_sonarReloadDuration = tuning.readFloat("m_sonarReloadDuration");
    m_DRCUpgradeLevel = tuning.readInt("m_DRCUpgradeLevel");
    m_ManualSonar = tuning.readFloat("m_ManualSonarRadius");
    manualDuration_ = tuning.readFloat("m_ManualSonarDuration");
    manualReload_ = tuning.readFloat("m_ManualSonarReloadDuration");
    m_AutomaticSonar = tuning.readFloat("m_AutomaticSonarRadius");
    autoDuration_ = tuning.readFloat("m_AutomaticSonarDuration");
    autoReload_ = tuning.readFloat("m_AutomaticSonarReloadDuration");
    m_DBG_SonarForceGreenCircleScale = tuning.readFloat("m_DBG_SonarForceGreenCircleScale");
    for (size_t i = 0, count = values.arraySize("m_AreaTextNameToOasis"); i < count; i++) {
        const reflx::View entry = values.element("m_AreaTextNameToOasis", i);
        m_AreaTextNameToOasis.push_back(
            {entry.i32Field("m_nameEnumValue").value_or(0), entry.i32Field("m_OasisId").value_or(0)});
    }

    // The exits' elements, each exit's then its text (the four exits of exits_)
    static const char* kExits[] = {"dps_minimap_sortie1",      "dps_minimap_text_sortie1", "dps_minimap_sortie2",
                                   "dps_minimap_text_sortie2", "dps_minimap_sortie3",      "dps_minimap_text_sortie3",
                                   "dps_minimap_sortie4",      "dps_minimap_text_sortie4"};

    // 0x101252B0
    for (size_t i = 0; i < exits_.size(); i++) exits_[i] = std::make_unique<HudElement>(kExits[i], i32(kHudPlayer));
    touchRectsReset();  // 0x101EB830 (+0x444 cleared before it)
}

MiniMap::~MiniMap() {
    // 0x101E7870: with a controller, the trust question's zones given back (0x101E8560)
    trustZonesFree();
}

void MiniMap::methodsRegister() { Rabbids::methodsRegister(kClassName, miniMapMethods); }

CAM_BaseCamera* MiniMap::camera() const {
    // 0x1001AE70 on its object
    return object ? instanceOf<CAM_BaseCamera>(object) : nullptr;
}

void MiniMap::reset() {
    // 0x101EE830
    DRCApplication::reset();  // 0x101CF890
    shown_ = false;    // (the base's +0xC4)
    visibleSet(true);  // 0x101E85B0(1)
}

void MiniMap::init() {
    // 0x101EDDC0
    state_ &= ~kStateUnknown20000;
    flags_ &= ~kScreenReady;
    on_ = false;
    zone1_ = zone2_ = PlayerManager::kZones;
    trustZones_[0] = trustZones_[1] = PlayerManager::kZones;
    shown_ = false;

    // (The floors' reveal lists, +0x268 and +0x258, emptied by the reset 0x101EDDC0: nothing in the DLL ever
    // puts an entry in them, T220 (1))
    renderParams_ = nullptr;
    touchRectsReset();  // 0x101EB830
    state_ &= ~kStateSonarRunning;
    greenAlpha_ = 1;
    sonarCycle_ = 0;
    sonarTime_ = 0;
    sonarUsedTime_ = 0;
    blackShown_ = false;
    floorIndex_ = hubFloorIndex_ = kFloorIndexNone;
    floorId_ = -1;
    floorsDirty_ = false;
    floorObjectives_ = {};
    exitCount_ = 0;
    touched_ = false;
}

void MiniMap::start() {
    // 0x101EDC20
    if (!(flags_ & kScreenReady)) flags_ = (flags_ & ~kScreenReady) | (ready() ? kScreenReady : 0u);  // vt+0x80

    // The game player's camera slot 1's camera kept (+0x1E0: its object's reference, 0x1000B810), its own
    // put there. [I] The DLL reads the game player (+0x98) without a test: none here leaves the slots
    savedCamera_ = player_ ? player_->cameras[1] : nullptr;
    if (player_) player_->cameraSet(1, camera());  // 0x1001AE70, 0x1019A7C0
    lastPlayer_ = playerPos();

    // Above it by m_cameraDistanceClose (DAT_1035C0E8: (0, 0, 1)), its sight −DAT_1035C0DC (0, −1, 0)
    // and its banking DAT_1035C0E8
    const Gear::Vec3 position{lastPlayer_.x + 0.0f * m_cameraDistanceClose,
                              lastPlayer_.y + 0.0f * m_cameraDistanceClose,
                              lastPlayer_.z + 1.0f * m_cameraDistanceClose};
    object->posSet(&position);  // vt+0x1C
    const Gear::Vec3 sight{-0.0f, -1.0f, -0.0f}, banking{0.0f, 0.0f, 1.0f};
    object->sightBankingSet(&sight, &banking);  // vt+0x30
    state_ &= ~kStateOn;
    dotsInRadius_ = 0;
}

void MiniMap::activeSet(bool on) {
    // 0x101EBEF0
    DRCApplication::activeSet(on);  // 0x101CF350
    if (!(flags_ & kScreenReady)) flags_ = (flags_ & ~kScreenReady) | (ready() ? kScreenReady : 0u);
    PlayerManager* playerManager = PlayerManager::instance();  // (the controller, +0xA0)
    if (!on) {
        // The kept camera given back to the slot (0x1001AE70 on its object, 0x1019A7C0), the reference
        // released
        if (savedCamera_ && player_) {
            player_->cameraSet(1, savedCamera_);
            savedCamera_ = nullptr;
        }

        if (shown_) {
            shown_ = false;
            if (zone1_ != PlayerManager::kZones) {
                if (playerManager) playerManager->zoneRemove(zone1_);  // 0x10196BE0
                zone1_ = PlayerManager::kZones;
            }

            if (zone2_ != PlayerManager::kZones) {
                if (playerManager) playerManager->zoneRemove(zone2_);
                zone2_ = PlayerManager::kZones;
            }
        }

        if (popupShown_) popupClose();  // 0x101EB770
    } else {
        if (!shown_) {
            // Its touch zones (0x10196AF0): (0.87, 0.8)-(1, 1) and (0.35, 0)-(0.65, 0.15); shown; the
            // manager's elements laid out for it (0x102AF880)
            if (zone1_ != PlayerManager::kZones) {
                if (playerManager) playerManager->zoneRemove(zone1_);
                zone1_ = PlayerManager::kZones;
            }

            zone1_ = playerManager ? playerManager->zoneAdd(kZone1Left, kZone1Top, kZone1Right, kZone1Bottom)
                                   : PlayerManager::kZones;
            if (zone2_ != PlayerManager::kZones) {
                if (playerManager) playerManager->zoneRemove(zone2_);
                zone2_ = PlayerManager::kZones;
            }

            zone2_ = playerManager ? playerManager->zoneAdd(kZone2Left, kZone2Top, kZone2Right, kZone2Bottom)
                                   : PlayerManager::kZones;
            shown_ = true;
            if (manager_) manager_->elementsShow(this);
        }

        // The slot's camera kept (+0x1E0 released, then a reference to the slot's camera's object with
        // one, 0x1000B810), its own put there (0x1001AE70, 0x1019A7C0)
        savedCamera_ = player_ ? player_->cameras[1] : nullptr;
        if (player_) player_->cameraSet(1, camera());
        popupObject_ = nullptr;  // (+0x428, +0x42C)
        popupShown_ = false;     // (+0x430)
    }

    state_ = (state_ & ~kStateOn) | (on ? kStateOn : 0u);
}

bool MiniMap::ready() {
    // 0x101EB950
    DRCApplication::ready();  // 0x101CF0B0
    state_ |= kStateCameraPlaced;
    soundKit_.init(object);  // 0x10039B30 (its own list +0x2BC untracked, 0x10039B10)
    iconsForget();           // 0x101E8260
    soundTimer_ = 0;
    if (!black_) {
        black_ = std::make_unique<HudElement>("dps_blackMiniMap", i32(kHudPlayer));  // PTR_u_dps_blackMiniMap_10359EB0
        black_->elementCreate();  // vt+0x14
    }

    newDot_ = false;
    for (auto& exit : exits_) exit->elementCreate();

    // Visible unless the AI manager's game manager's HUD gauges are hidden (0x10288C10)
    const GameManager* gameManager = GameManager::instance();
    visibleSet(!gameManager || gameManager->hudGaugesShown());  // 0x101E85B0
    selected_ = nullptr;  // (+0x418's reference released)

    return true;
}

bool MiniMap::sonarUsedRecently() const {
    // 0x101EC230
    return g_AIFunctionTable->TIME_Get() - sonarUsedTime_ < 1.0f;
}

void MiniMap::visibleSet(bool visible) {
    // 0x101E85B0
    visible_ = visible;
    if (renderParams_) g_AIFunctionTable->MDF_ControlApplySet(renderParams_, visible ? 0 : 1);
    levelRead();  // 0x101EDA10
    if (!black_) {
        black_ = std::make_unique<HudElement>("dps_blackMiniMap", i32(kHudPlayer));
        black_->elementCreate();
    }

    minimapLog(kLogVisibility, object, visible ? 1 : 0);  // (tools)
    const AppInventory* inventory = manager_ ? manager_->inventory() : nullptr;
    if (0 < m_DRCUpgradeLevel && !(inventory && inventory->naked())) {  // 0x102ABDB0
        blackShown_ = !visible;
        return;
    }

    blackShown_ = true;
    black_->visibleSet(true);
    black_->update(g_AIFunctionTable->TIME_GetDT());
}

void MiniMap::levelRead() {
    // 0x101EDA10: the players list's game player 0 (0x102DBCF0, +0x10C8) and the manager
    PlayerManager* playerManager = PlayerManager::instance();
    Player* gamePlayer = playerManager && playerManager->slotActive(0) ? playerManager->player(0) : nullptr;
    if (!gamePlayer || !manager_) return;
    m_DRCUpgradeLevel = gamePlayer->drcLevel;  // 0x1019A070
    if (m_DRCUpgradeLevel < kUpgradeLevelAutomatic) {
        m_sonarRadius = m_ManualSonar;
        m_sonarDuration = manualDuration_;
        m_sonarReloadDuration = manualReload_;
        m_sonarAutoReload = false;
    } else {
        m_sonarRadius = m_AutomaticSonar;
        m_sonarDuration = autoDuration_;
        m_sonarReloadDuration = autoReload_;
        m_sonarAutoReload = true;
    }

    const AppInventory* inventory = manager_->inventory();
    blackShown_ = !(m_DRCUpgradeLevel != 0 && !(inventory && inventory->naked()));
}

void MiniMap::iconsForget() {
    // 0x101E8260
    dots_.clear();
    if (player_)
        if (HudDrc* hud = hudDrc()) {
            if (HudElement* icon = hud->playerIcon(); icon && icon->element() >= 0 && g_FIRe_FIRe_Interface)
                g_FIRe_FIRe_Interface->movieElementCopies(icon->player(), icon->element(), nullptr, 0);
            for (u32 i = u32(markerIcons_.size()); i != 0; i--) HudDrc::itemRemove(i - 1);  // 0x1012AE60

            // 0x1012AEB0
            for (u32 i = u32(objectiveIcons_.size()); i != 0; i--) HudDrc::objectiveRemove(i - 1, false);
            for (u32 i = u32(arrowIcons_.size()); i != 0; i--) HudDrc::objectiveRemove(i - 1, true);
            for (HudElement* element : {hud->buttonSonar(), hud->buttonSonarGauge()}) {
                if (!element) continue;
                element->visibleSet(false);  // 0x10098A80(0)
                if (element->frame() != 1 || (element->flags() & HudElement::kFlagFramePlays)) {
                    element->frameSet(1);
                    element->flagsSet((element->flags() & ~HudElement::kFlagFramePlays) | HudElement::kFlagFrameToSend);
                }
            }

            if (HudElement* popup = hud->minimapPopup()) popup->visibleSet(false);
            HudDrc::floorsReset();  // 0x1012A920
        }
    markerIcons_.clear();
    objectiveIcons_.clear();
    arrowIcons_.clear();
    arrowsUsed_ = 0;
}

void MiniMap::touchRectsReset() {
    // 0x101EB830
    trustRects_[3] = {kTrustPromptX, kTrustPromptY, 0.0f};  // +0x330
    state_ |= kStateTrustEnabled;
    trustText_ = {trustRects_[3].x, trustRects_[3].y - kTrustTextRise, trustRects_[3].z};  // +0x33C
    trustRects_[0] = {kTrustButton0X, kTrustButtonY, 0.0f};  // +0x30C
    trustRects_[1] = {kTrustButton1X, kTrustButtonY, 0.0f};  // +0x318
    trustRects_[2] = {kTrustButton2X, kTrustButtonY, 0.0f};  // +0x324
    trustSize_ = kTrustButtonSize;  // +0x348
    trustReset();  // 0x101EBE60
}

void MiniMap::popupClose() {
    // 0x101EB770
    if (!popupShown_) return;
    if (HudDrc* hud = hudDrc()) {
        HudDrc::popupDisplay(false, "", 0, "", kBlankPopupValue, "", kBlankPopupValue, "", kBlankPopupValue, "",
                             kBlankPopupValue);  // 0x1012A140 (DAT_103191A0: L"")
        if (HudElement* popup = hud->minimapPopup()) popup->visibleSet(false);
    }

    popupShown_ = false;
    popupObject_ = nullptr;
}

void MiniMap::update(f32 dt) {
    // 0x101EDF30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    DRCManager* drcManager = manager_;
    const GameFlow* flow = GameFlow::instance();
    const u32 gameFlags = flow ? flow->flags() : 0;  // (the universe's +0x10CC's +0x84)

    // The picture in picture (the game player's +0x27, 0x1019A900): on, the inventory not naked
    // (0x102ABDB0), the Prepper pad held or the game flags' bit 6 (0x102AC040), the flow in play (1)
    // without its life ended (+0x14), the pause (0x10), 8, FIRe's video players (+0x2C 0x240) nor the
    // cinematic camera (0x200)
    bool pictureInPicture = false;
    if (on_ && drcManager && flow) {
        const AppInventory* inventory = drcManager->inventory();
        const bool naked = inventory && inventory->naked();
        const bool padHeld = (gameFlags & GameFlow::kFlagMultiplayer) || drcManager->hasPrepperPad();

        pictureInPicture = !naked && padHeld && (gameFlags & kGameFlagInSession) && !flow->lifeEnded() &&
                           !(gameFlags & GameFlow::kFlagPaused) && !(gameFlags & GameFlow::kFlagLifeEnd) &&
                           flow->firePlayers() != kFirePlayersVideo && !(gameFlags & GameFlow::kFlagCinematicCamera);
    }

    if (player_) player_->minimapShownSet(pictureInPicture);
    if (!player_ || !player_->minimapShown) return;  // 0x1019A380
    cameraBanking_ = object->bankingGet();  // (vt+0x34)
    levelRead();  // 0x101EDA10
    if (blackShown_) {
        player_->minimapShownSet(false);
        black_->visibleSet(true);
        black_->update(ai.TIME_GetDT());
        return;
    }

    black_->visibleSet(false);
    black_->update(ai.TIME_GetDT());
    player3D_ = playerPos();
    ai.CAM_View3Dto2D(1, &player3D_, &player2D_);
    renderParams_ = ai.WOR_MDFGetByID(kRenderParamsType, kMiniMapRenderParamsId);  // the worlds' MiniMap.rdp

    // On, or the manager's GamePad touch requests (+0x629 / +0x628: [I] never), or the inventory shown
    // (0x102ABDD0). Jammed: the manager's jamming mask this frame (+0x670)
    const bool inventoryShown = drcManager && drcManager->inventoryShown();
    if (on_ || inventoryShown) {
        const bool jammed = drcManager && drcManager->jamMask() != 0;
        if (!jammed) {
            if (!(drcManager && drcManager->inventoryShown())) cameraUpdate(dt);  // 0x101EC570
            trustUpdate(dt);  // 0x101ECB50
        }

        markerIconsUsed_ = field374_ = markersCount_ = 0;

        // 0x80000: the minimap current (0x102ABD10(0xB)) without a request (0x102ABF40); 0x40000: that or
        // the inventory shown
        const bool current =
            drcManager && drcManager->current() == DRCManager::kMiniMap && !drcManager->requestPending();
        state_ = (state_ & ~kStateMinimapCurrent) | (current ? kStateMinimapCurrent : 0u);
        const bool icons = (state_ & kStateMinimapCurrent) || (drcManager && drcManager->inventoryShown());
        state_ = (state_ & ~kStateIconsDrawn) | (icons ? kStateIconsDrawn : 0u);
        sonarUpdate(dt);  // 0x101ECBE0
        if (!jammed) {
            sonarSound(dt);  // 0x101ED8F0
            if (!(gameFlags & GameFlow::kFlagPaused) && !(gameFlags & GameFlow::kFlagLoading)) {
                if (kIconsDelay < onTime_) {
                    objectivesUpdate(dt);  // 0x101E9F10
                    playerUpdate();  // 0x101EAF60
                    doorsUpdate(dt);  // 0x101E91D0
                    markersUpdate(dt);  // 0x101E9450
                    trustDraw();  // 0x101E98E0
                    floorsUpdate();  // 0x101E9990
                    dangersUpdate(dt);  // 0x101E8BB0
                    exitsUpdate();  // 0x101E86E0
                }

                // With the HUD's GamePad part, the marker icons past those used this frame (+0x370)
                // removed (0x1012AE60) and freed, the last first
                if (hudDrc())
                    while (markerIconsUsed_ < markerIcons_.size()) {
                        HudDrc::itemRemove(u32(markerIcons_.size()) - 1);
                        markerIcons_.pop_back();
                    }
            }
        }
        // (+0x444's 0x3C0, the delayed reveal of the floors' VIF instances at 0x101EE3A0..0x101EE4D0 (the
        // lists +0x258 / +0x274): the count is never set from 0 and the lists are never filled anywhere in the
        // DLL, so the step never runs: nothing to mirror, T220 (1))
    }

    for (auto& exit : exits_) exit->update(dt);  // vt+0x10
}

// rabbids::MiniMap's camera: above the player looking down, the player's sight up
// (docs/gameplay/minimap.md 3).
namespace {

// The blend's weight kept to 0..1 as the DLL does (each bound tested against the unkept value)
f32 weightKept(f32 t) {
    f32 weight = t;
    if (t < 0.0f) weight = 0.0f;
    if (1.0f - t < 0.0f) weight = 1.0f;
    return weight;
}

Gear::Vec3 lerp(const Gear::Vec3& from, const Gear::Vec3& to, f32 weight) {
    return {(to.x - from.x) * weight + from.x, (to.y - from.y) * weight + from.y, (to.z - from.z) * weight + from.z};
}

}  // namespace

void MiniMap::cameraUpdate(f32 dt) {
    // 0x101EC570
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;

    // The zoom's transition (2): its time over m_cameraZoomDuration; at its end the distance switched
    // (1 toggled, 2 cleared), else the distance's difference so far
    f32 zoom = 0.0f;
    if (state_ & kStateZooming) {
        zoomTime_ = dt / m_cameraZoomDuration + zoomTime_;
        if (1.0f <= zoomTime_) {
            state_ = (~state_ & kStateClose) | (state_ & ~(kStateClose | kStateZooming));
            zoomTime_ = 0.0f;
        } else if (!(state_ & kStateClose)) {
            zoom = (m_cameraDistanceClose - m_cameraDistanceFar) * zoomTime_;
        } else {
            zoom = (m_cameraDistanceFar - m_cameraDistanceClose) * zoomTime_;
        }
    }

    const Gear::Vec3 player = playerPos();  // 0x1019A150
    const Gear::Vec3 sight = playerSight();  // 0x1019A180
    const Gear::Vec3 moved{lastPlayer_.x - player.x, lastPlayer_.y - player.y, lastPlayer_.z - player.z};
    const Gear::Vec3 turned{lastSight_.x - sight.x, lastSight_.y - sight.y, lastSight_.z - sight.z};
    const bool hasMoved = ai.MTH_VecNullEpsilon(&moved) == 0;
    const bool hasTurned = ai.MTH_VecNullEpsilon(&turned) == 0;

    if (hasMoved) popupClose();  // 0x101EB770
    const f32 distance = (state_ & kStateClose) ? m_cameraDistanceClose : m_cameraDistanceFar;
    if (!(state_ & kStateCameraPlaced)) {
        if (!hasMoved && !hasTurned) {
            // Left where it is, moved by the touch's scroll, at the distance above the last place; the
            // recal to come from there
            const Gear::Vec3 at = object->posGet();  // vt+0x18
            const Gear::Vec3 position{cameraScroll_.x + at.x, cameraScroll_.y + at.y, distance + zoom + lastPlayer_.z};

            object->posSet(&position);  // vt+0x1C
            state_ |= kStateCameraRecal;
            recalFrom_ = position;
            recalFromSight_ = sight;
            recalTime_ = 0.0f;
        } else {
            state_ |= kStateCameraPlaced;
        }
    } else {
        Gear::Vec3 position{player.x, player.y, distance + zoom + lastPlayer_.z};
        Gear::Vec3 up = playerSight();
        const Gear::Vec3 down{-0.0f, -0.0f, -1.0f};  // −DAT_1035C0E8

        if (state_ & kStateCameraRecal) {
            recalTime_ = dt / m_cameraAutoRecalDuration + recalTime_;
            if (1.0f <= recalTime_) {
                state_ &= ~kStateCameraRecal;
            } else {
                const f32 t =
                    m_cameraAutoRecalCurve ? ai.MTH_FloatCurve(m_cameraAutoRecalCurve, recalTime_) : recalTime_;
                const f32 weight = weightKept(t);

                position = lerp(recalFrom_, position, weight);
                up = lerp(recalFromSight_, up, weight);
            }
        }

        object->posSet(&position);  // vt+0x1C
        object->sightBankingSet(&down, &up);  // vt+0x30
    }

    lastPlayer_ = player;
    lastSight_ = sight;
}

// rabbids::MiniMap's floors: the player's floor and the HUD's floors' indicator (docs/gameplay/minimap.md 4.6).
namespace {

// The floors' indicator is sent for two floors or more (setZMinimapEvent); fewer reset it
constexpr i32 kFloorsForIndicator = 2;

// A floor's mark (setZMinimapObjectiveEvent, 0x1012A3A0): none without objectives, the player's floor, another
constexpr i32 kFloorMarkNone = 0;
constexpr i32 kFloorMarkPlayer = 1;
constexpr i32 kFloorMarkOther = 2;

}  // namespace

void MiniMap::floorsUpdate() {
    // 0x101E9990
    PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const u32 previous = floorIndex_;
    const Gear::Vec3 player = playerPos();

    // The player's floor (0x102DAE30) and its ID; its hub's floors' index of the player with a live hub
    playerManager->minimapFloorOf(player, &floorIndex_);
    const auto& floors = playerManager->minimapFloors();
    OBJ* hub = nullptr;
    if (floorIndex_ < floors.size()) {
        floorId_ = floors[floorIndex_].floor;
        hub = floors[floorIndex_].hub ? ai.SCR_ObjRefResolve(floors[floorIndex_].hub) : nullptr;
    } else {
        floorId_ = 0;
    }

    if (hub)
        playerManager->minimapFloorOf(player, &hubFloorIndex_, hub);
    else
        hubFloorIndex_ = 0;
    const GameManager* gameManager = GameManager::instance();
    HudDrc* hud = hudDrc();
    if (gameManager && !gameManager->hudGaugesShown()) {
        // The HUD hidden by a cinematic (0x10288C10): the indicator reset, to send again after
        if (hud) HudDrc::floorsReset();  // 0x1012A920
        floorsDirty_ = true;
        return;
    }

    // (The lowest, highest and range of the IDs asked, 0x102DA990 / 0x102DA900 / 0x102DAB00: unused)
    const i32 idCount = playerManager->minimapFloorCount();  // 0x102DAA20

    // The objectives on each floor: an objective's own floor (+0x110, +0x114), else its object's floor's
    // (0x102DAE30) rank (0x102D9040), at least 0. Not the ones the lost items leave out (the save
    // manager's +0xBF8 with the active mission of m_HasGenericObjective: all but the generic one 0xB's)
    std::array<i32, kFloorSlots> counts{};
    for (const auto& entry : playerManager->minimapObjectives()) {
        const MiniMap_Objective* objective = entry.instance;
        OBJ* objectiveObject = entry.object ? ai.SCR_ObjRefResolve(entry.object) : nullptr;
        if (!objective || !objectiveObject) continue;  // [I] the DLL reads a gone object's position: none listed here
        if (objective->hiddenByLostItems()) continue;  // 0x101E9990: not counted
        i32 rank = 0;
        if (!objective->useObjectiveFloor()) {
            u32 index = 0;
            playerManager->minimapFloorOf(objectiveObject->posGet(), &index);
            if (index < floors.size()) rank = playerManager->minimapFloorRank(floors[index].floor);
        } else {
            rank = playerManager->minimapFloorRank(objective->objectiveFloor());
        }

        if (rank < 0) rank = 0;  // MTH_IntMax(0, rank)

        // ([I] a rank past 5 writes past the DLL's six: none in the data)
        if (rank < kFloorSlots) counts[size_t(rank)]++;
    }

    if (!playerManager->minimapFloorsChanged())
        for (i32 i = 0; i < kFloorSlots; i++)
            if (counts[size_t(i)] != floorObjectives_[size_t(i)]) playerManager->minimapFloorsChangedSet(true);
    if (floorsDirty_) {
        playerManager->minimapFloorsChangedSet(true);
        floorsDirty_ = false;
    }

    if (floorIndex_ == previous && !playerManager->minimapFloorsChanged()) return;
    if (!hud) return;
    playerManager->minimapFloorsChangedSet(false);
    if (idCount < kFloorsForIndicator) {
        HudDrc::floorsReset();  // 0x1012A920
        minimapLog(kLogFloors, object, idCount, -1);  // (tools)
        return;
    }

    // setZMinimapEvent (0x1012A240): at most six floors, the player's rank twice, the IDs (0x102DABC0);
    // then each floor's mark (0x1012A3A0): 0 without objectives, 1 on the player's floor, 2 another
    const std::vector<i32> ids = playerManager->minimapFloorList();
    const i32 rank = playerManager->minimapFloorRank(floorId_);
    HudDrc::floorsSet(idCount < kFloorSlots ? idCount : kFloorSlots, rank, rank, ids);
    for (i32 i = 0; i < kFloorSlots; i++) {
        floorObjectives_[size_t(i)] = counts[size_t(i)];
        i32 mark = kFloorMarkPlayer;
        if (counts[size_t(i)] == 0)
            mark = kFloorMarkNone;
        else if (rank != i)
            mark = kFloorMarkOther;
        HudDrc::floorObjectiveSet(i, mark);
    }

    minimapLog(kLogFloors, object, idCount, rank);  // (tools)
}

}  // namespace Rabbids
