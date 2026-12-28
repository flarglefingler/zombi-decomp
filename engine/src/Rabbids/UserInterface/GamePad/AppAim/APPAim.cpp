// APPAim.cpp: the GamePad's aim application (rabbids::APPAim, registered 0x101DD630), its application side:
// the constructor reading the reflected fields, the phases (reset, update, activeSet, the opening, shown and
// closing phases), the sniper's scope (zoom, iron sight, HUD indicators) and the view's matrix, which the
// sniper and the scanner share (the base at the opening, its turn each shown frame, the shot's kick).
// The scanner's own parts are in AppAimScan.cpp, AppAimScanner.cpp and AppAimScannerHud.cpp.
// Was: app_aim.cpp, app_aim_view.cpp.
// Docs: docs/gameplay/firearms.md 8.8, docs/gameplay/scanner.md 3.

#include "Rabbids/UserInterface/GamePad/AppAim/APPAim.h"

#include <cmath>

#include "Rabbids/Camera/CAM_PlayableActorCamera.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Effects/WeatherManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Math/Matrix.h"
#include "Rabbids/Puppet/HumanPuppet.h"

namespace Rabbids {

namespace {

// The GamePad's HUD (FIRe player 4): the sniper's zoom indicators and its scope event
constexpr u32 kGamePadHudPlayer = 4;

// The player's voice kit items the sniper plays (0x101D6CF0 on opening, 0x101D74B0 on closing)
constexpr i32 kSniperOpenVoiceItem = 0x12;
constexpr i32 kSniperCloseVoiceItem = 0x13;

// The actor's views the sight changes (0x101D8090): the first four
constexpr u32 kActorViewsMask = 0xF;

// A puppet's kind (+0x288): the third person's holds the sniper's depth range
constexpr i32 kPuppetKindThirdPerson = 2;

// The context the opening gives the object's camera in the game player's slot 1 (0x101D6CF0)
constexpr i32 kScopeCameraContext = 6;

// The worlds' post-process modifiers (class 0x28) the closing turns off: 0xCB the ordinary view's, 0xCC the
// scanner's (0x101D8640, 0x101D88C0); 0xCD [I] untraced, only turned off here
constexpr i64 kPostProcessModifierClass = 0x28;
constexpr i32 kPostProcessModifierOrdinaryView = 0xCB;
constexpr i32 kPostProcessModifierScanner = 0xCC;
constexpr i32 kPostProcessModifierThird = 0xCD;

// The mouse wheel's button masks (the shipped Mng_Player keyboard map's slots 106 / 107; actions 0x104 /
// 0x105): [I] named by what they do here
constexpr i64 kWheelMaskToSecondZoom = 8;
constexpr i64 kWheelMaskToFirstZoom = 16;

// 0x101D7A80: a shown frame's step of the zoom toward its endpoint
constexpr f32 kZoomStepToMin = 0.3f;       // 30% of the remaining distance to the min endpoint
constexpr f32 kZoomRemainingToMax = 0.7f;  // 70% of the remaining distance kept toward the max endpoint

// 0x101D6100: the limits are in degrees; the scanner's view sits 0.17 m along its sight from the head
constexpr f32 kDegreesToRadians = 0.017453292f;
constexpr f32 kScannerViewForward = 0.17f;

// An array field of the class defaults as (first, second) pairs of two integer fields of its entries
std::vector<std::pair<i32, i32>> pairs(const reflx::View& values, const char* list, const char* first,
                                       const char* second) {
    std::vector<std::pair<i32, i32>> out;
    for (size_t i = 0, count = values.arraySize(list); i < count; i++) {
        const reflx::View entry = values.element(list, i);
        out.emplace_back(entry.i32Field(first).value_or(-1), entry.i32Field(second).value_or(-1));
    }

    return out;
}

}  // namespace

APPAim::APPAim(const reflx::View& values) : DRCApplication(values) {
    // 0x101DD630; DRC_AppSniper.reflx 33004E2B over the class defaults: mode 1, 2/4 zoom
    // steps, 0.135/0.49 m iron-sight offsets and WPN_Crossbow_IronSight_DRC.obj 5AD042D1.
    // The same class also reads
    // the scanner's lists below (the sniper's are empty).
    currentType_ = values.i32Field("m_currentType").value_or(0);
    zoomMin_ = values.i32Field("m_Zoom_MinZoom").value_or(0);
    zoomMax_ = values.i32Field("m_Zoom_MaxZoom").value_or(0);
    modelOffsetMin_ = values.f32Field("m_Model_OffsetY_MinZoom").value_or(0);
    modelOffsetMax_ = values.f32Field("m_Model_OffsetY_MaxZoom").value_or(0);
    m_Model_IronSight = values.keyField("m_Model_IronSight").value_or(0);
    duration_ = -1.0f;  // 0x101D4900 (+0x90): the aim application has no timed close

    // (i32(...): make_unique takes the player as an int prvalue, as the literal was; a constant would be a reference)
    // 0x101D4900 makes both player-4 FIRe elements for the sniper's two zoom indicators.
    zoom2Hud_ = std::make_unique<HudElement>("dps_sniper_x2", i32(kGamePadHudPlayer));
    zoom4Hud_ = std::make_unique<HudElement>("dps_sniper_x4", i32(kGamePadHudPlayer));

    // 0x101DD630's lists (s_scannedEntity {m_scannerPickableType, m_oasisRank}, s_scannedItem
    // {m_InventoryItemType, m_oasisRank}, s_matchup_ScannerPickable_InventoryItem
    // {m_scannerPickableType, m_InventoryItemType}); the scanner's own fields aren't read
    for (auto [type, rank] : pairs(values, "m_scannedEntities", "m_scannerPickableType", "m_oasisRank"))
        m_scannedEntities.push_back({type, rank});
    for (auto [type, rank] : pairs(values, "m_scannedItems", "m_InventoryItemType", "m_oasisRank"))
        m_scannedItems.push_back({type, rank});
    for (auto [scannerType, itemType] :
         pairs(values, "m_matchupScannerInventory", "m_scannerPickableType", "m_InventoryItemType"))
        m_matchupScannerInventory.push_back({scannerType, itemType});
    for (size_t i = 0, count = values.arraySize("m_scannedBlockers"); i < count; i++) {
        const reflx::View entry = values.element("m_scannedBlockers", i);
        m_scannedBlockers.push_back({entry.i32Field("m_blockerType").value_or(-1),
                                     entry.i32Field("m_unblockerType").value_or(-1),
                                     entry.i32Field("m_helpOasisRank").value_or(-1)});
    }

    // The scanner's fields (mode 3; docs/gameplay/scanner.md 3)
    Tuning tuning(values, kClassName);
    m_ScannerFocal = tuning.readFloat("m_ScannerFocal");
    m_scannerDistanceHysteresis = tuning.readFloat("m_scannerDistanceHysteresis");
    m_targetValidationDistanceMin2D = tuning.readFloat("m_targetValidationDistanceMin2D");
    m_targetValidationDistanceMin2DHysteresis = tuning.readFloat("m_targetValidationDistanceMin2DHysteresis");
    m_targetScanDurationDefault = tuning.readFloat("m_targetScanDurationDefault");
    m_targetScanDecreaseDuration = tuning.readFloat("m_targetScanDecreaseDuration");
    m_DoorHacking_Duration = tuning.readFloat("m_DoorHacking_Duration");
    m_BlueLight_Object = tuning.readKey("m_BlueLight_Object");
    m_scannerObject = tuning.readKey("m_scannerObject");
    m_DRCUpgradeLevel = tuning.readInt("m_DRCUpgradeLevel");
    m_MaxVerticalAngle = tuning.readFloat("m_MaxVerticalAngle");
    m_MaxHorizontalAngle = tuning.readFloat("m_MaxHorizontalAngle");
    m_AimSniper_RecoilShoot = curveGet(tuning.readKey("m_AimSniper_RecoilShoot"));
    m_Pad_CoefRotationFromAimView_Scanner = tuning.readFloat("m_Pad_CoefRotationFromAimView_Scanner");
    m_Pad_CoefRotationFromAimView_SniperInZoom2 = tuning.readFloat("m_Pad_CoefRotationFromAimView_SniperInZoom2");
    m_Pad_CoefRotationFromAimView_SniperInZoom4 = tuning.readFloat("m_Pad_CoefRotationFromAimView_SniperInZoom4");

    m_scannerDistanceDetection = tuning.readFloat("m_scannerDistanceDetection");
    m_ScannerEnabled = tuning.readBool("m_ScannerEnabled");
    m_ScannerRange = tuning.readFloat("m_ScannerRangeShort");
    rangeMedium_ = tuning.readFloat("m_ScannerRangeMedium");
    rangeHigh_ = tuning.readFloat("m_ScannerRangeHigh");
    m_detectCCTV = tuning.readBool("m_detectCCTV");
    m_analyseCCTV = tuning.readBool("m_analyseCCTV");
    m_detectBlockers = tuning.readBool("m_detectBlockers");
    m_analyseBlockers = tuning.readBool("m_analyseBlockers");
    m_detectPickUpAndContainers = tuning.readBool("m_detectPickUpAndContainers");
    m_analysePickUpAndContainers = tuning.readBool("m_analysePickUpAndContainers");
    m_detectMessages = tuning.readBool("m_detectMessages");
    m_analyseMessages = tuning.readBool("m_analyseMessages");
    m_detectZombies = tuning.readBool("m_detectZombies");
    m_analyseZombies = tuning.readBool("m_analyseZombies");
    m_DoorHackingDevice = tuning.readBool("m_DoorHackingDevice");
    m_Display_CCTV_Camera_Arrow = tuning.readBool("m_Display_CCTV_Camera_Arrow");
}

APPAim::~APPAim() = default;

void APPAim::reset() {
    // 0x101DD3D0: base reset, the scope's state and elements reset.
    scopeEnd();
    DRCApplication::reset();

    // Its sound helper on its object (0x10039B30), the scan's list untracked (0x10039B10, +0x514)
    sounds_.init(object);
    oneShots_ = {{-1}, -1};
    if (currentType_ == kModeScanner) {
        // The texts to load again (+0x4AC), the blue light's lists emptied (+0x3A8, +0x3B4), +0x3C4 −1;
        // the blue light's flares (VFX_BlueLight_Third(_Flare).obj 5800B3D0 / 5800B3D6) resolved and
        // hidden
        texts_.clear();
        for (u32 key : {kBlueFlare, kBlueFlare2}) {
            if (OBJ* flare = blueFlare(key)) g_AIFunctionTable->OBJ_ControlRenderSet(flare, 0);
        }
    }

    zoom_ = 1.0f;
    zoomAtMin_ = true;
}

void APPAim::update(f32 dt) {
    // 0x101DD0F0 first runs the base phase update, then tests actions 0x104 / 0x105. The shipped
    // Mng_Player keyboard map binds those to slots 106 / 107: mouse wheel masks 8 / 16.
    DRCApplication::update(dt);

    // Ready (+0xD0's 2) and on: the time on (+0x3A0) counted and, the scanner's, its scan (0x101DBA40)
    if (isReady() && on_) {
        scanTime_ = scanTime_ + dt;
        if (currentType_ == kModeScanner) scanUpdate(dt);
    }

    if (currentType_ == kModeSniper && on_ && g_AIFunctionTable) {
        if (g_AIFunctionTable->IO_MouseButtonJustPressed(kWheelMaskToSecondZoom)) zoomAtMin_ = false;
        if (g_AIFunctionTable->IO_MouseButtonJustPressed(kWheelMaskToFirstZoom)) zoomAtMin_ = true;
    }

    if (zoom2Hud_) {
        zoom2Hud_->elementCreate();
        zoom2Hud_->update(dt);
    }

    if (zoom4Hud_) {
        zoom4Hud_->elementCreate();
        zoom4Hud_->update(dt);
    }
}

std::string APPAim::name() const {
    // APPAim vt+0x68 (0x101D7F10): the mode's DRC title.
    if (currentType_ == kModeSniper) return "AIM";
    if (currentType_ == kModeBinocular) return "BINOCULAR";
    return DRCApplication::name();
}

void APPAim::activeSet(bool on) {
    // 0x101DB490: turn the base application on/off, then begin/clear the sniper's scope state.
    DRCApplication::activeSet(on);

    // Its last call, in every mode: the weather's DRC rain gate (0x102B8A60), the rain around the
    // slot-1 camera (docs/gameplay/weather.md 3.1); nothing else here touches the weather, so it's
    // made here, before the modes' returns
    if (WeatherManager* weather = WeatherManager::instance()) weather->drcGateSet(on);
    scanTime_ = 0.0f;  // +0x3A0
    if (on) {
        // (the kick's time and flag cleared, +0x1DC / +0x1DA)
        recoilTime_ = 0.0f;
        recoilOn_ = false;
    }

    if (currentType_ == kModeScanner) {
        scannerActiveSet(on);

        // Off: the closing phase at once (vt+0xA0(0) -> vt+0x94, 0x101D74B0)
        if (!on) closingStart(0.0f);
        return;
    }

    if (currentType_ != kModeSniper) return;

    // Off: the closing phase at once (vt+0xA0(0), 0x101CF070 -> 0x101D74B0: the scope's end and its
    // camera out of the game player's slot 1)
    if (!on) closingStart(0.0f);
    if (on) sightViews();  // 0x101DB490 -> 0x101D8090

    // 0x101DB490 clears the visible bit and queues a visibility update for both elements
    // when mode 1 is activated. They exist for the DRC interface, but the PC scope movie
    // leaves them hidden; 0x101D7A80 changes their frames without showing them.
    if (zoom2Hud_) zoom2Hud_->flagsSet((zoom2Hud_->flags() & ~1u) | 2u);
    if (zoom4Hud_) zoom4Hud_->flagsSet((zoom4Hud_->flags() & ~1u) | 2u);
}

bool APPAim::ready() {
    // 0x101D81C0: the base's player/controller test is shared by the sniper and scanner.
    return DRCApplication::ready();
}

bool APPAim::vt84() const {
    // 0x101D82D0: true only for the binocular mode.
    return currentType_ == kModeBinocular;
}

void APPAim::openingPhase(f32 dt) {
    // 0x101D6CF0: mode 1 installs this object's CAM_BaseCamera in the game player's camera slot 1
    // (0x1019A7C0) with the zoom +0x2B8 and context 6, which the views manager puts in the TV's view
    // 0 in place of the player's camera (0x102DFD80, its m_DisplayTarget 1 forced to 0; docs/
    // player.md, Camera, The views); the starting zoom is 2^-m_Zoom_MinZoom.
    if (currentType_ == kModeScanner) {
        scannerOpening();
        shownStart(dt);  // vt+0x98
        return;
    }

    if (currentType_ != kModeSniper || !player_ || !player_->camera()) return;
    sightViews();  // 0x101D8090, each opening frame
    if (!scopeOpened_) {
        zoom_ = std::ldexp(1.0f, -zoomMin_);
        zoomAtMin_ = true;

        // +0x124 is the reference to the kit object already in the world. 0x101D6100 toggles
        // that object directly; 0x101D74B0 hides it, without destroying a copy.
        if (m_Model_IronSight && g_ai_EngineInterface)
            ironSight_ = g_ai_EngineInterface->kitObjectGet(m_Model_IronSight);
        viewOpen();  // the common part

        // 0x101D6CF0: the actor's vt+0x98, voice kit 1 item 0x12 on opening.
        if (player_->actor) {
            SoundInstanceList list{{0}, 0};
            player_->actor->playSound(kSniperOpenVoiceItem, list, -1, -1, 1);
        }

        // The player camera's third person (the actor's vt+0x12C's camera, 0x10193630(0): its
        // context 1, which the puppets' set-up turns into the third-person puppet; docs/player.md,
        // The swap). [I] Not mirrored: the game flags' 0xA5 (0x101A0850)
        if (player_->actor && player_->actor->camera()) player_->actor->camera()->thirdPersonRequest(0);
        camera_ = instanceOf<CAM_BaseCamera>(object);  // 0x1001AE70
        player_->cameraSet(1, camera_);
        if (camera_) camera_->zoom = openingZoom_;
        if (ViewportManager* views = ViewportManager::instance()) views->layout();
        if (camera_) camera_->CAM_BaseCamera::contextSet(kScopeCameraContext);  // 0x10190A00

        // The controller's action set 1 (0x10196A90(1), not for the scanner's mode 3): the scope's
        // keys (RMB 0x10A the aim, LMB 0x10B the shot, R 0x10C the reload, T 0x10D), the move none
        if (controller_) controller_->actionSetSet(1);
        scopeOpened_ = true;
    }

    shownStart(dt);  // 0x101D6CF0 -> vt+0x98
}

void APPAim::shownStart(f32 dt) {
    // 0x101D7F40: the base's shown phase, and the sniper's scope render enabled.
    DRCApplication::shownStart(dt);
}

void APPAim::shownPhase(f32 dt) {
    // 0x101D7460: the base, the camera matrix (0x101D6100), then its zoom (0x101D7A80).
    DRCApplication::shownPhase(dt);
    if (currentType_ == kModeScanner) {
        sightViews();  // 0x101D8090
        if (!inHand()) viewUpdate(dt);  // 0x101D6100

        // 0x101D7A80: the zoom m_ScannerFocal (+0x2B8), the game player's camera slot 1's +0x34
        openingZoom_ = m_ScannerFocal;
        if (player_ && player_->cameras[1]) player_->cameras[1]->zoom = m_ScannerFocal;
        return;
    }

    if (currentType_ != kModeSniper) return;
    sightViews();  // 0x101D8090
    viewUpdate(dt);  // 0x101D6100
    scopeZoomUpdate();
    if (!scopeShown_) scopeEvent(true);
}

void APPAim::scopeZoomUpdate() {
    // 0x101D7A80, mode 1: bit 0 at +0x55C selects the min zoom endpoint. Its inverse branch
    // approaches the max endpoint by 70% of the remaining distance per shown frame; min uses 30%.
    const f32 minZoom = std::ldexp(1.0f, -zoomMin_);
    const f32 maxZoom = std::ldexp(1.0f, -zoomMax_);
    zoom_ = zoomAtMin_ ? zoom_ + (minZoom - zoom_) * kZoomStepToMin : maxZoom + (zoom_ - maxZoom) * kZoomRemainingToMax;

    // The game player's camera slot 1's +0x34, whose focal the views manager gives its view
    // (0x102E0A60)
    if (player_ && player_->cameras[1]) player_->cameras[1]->zoom = zoom_;

    // 0x101D7A80 writes opposite frame pairs to the two indicators as the zoom endpoint changes.
    if (zoom2Hud_ && zoom4Hud_) {
        zoom2Hud_->frameSet(zoomAtMin_ ? 2 : 1);
        zoom4Hud_->frameSet(zoomAtMin_ ? 1 : 2);
        zoom2Hud_->flagsSet((zoom2Hud_->flags() & ~4u) | 8u);
        zoom4Hud_->flagsSet((zoom4Hud_->flags() & ~4u) | 8u);
    }
}

void APPAim::closingPhase(f32 dt) {
    // 0x101D74B0: the scope model hidden and its HUD overlay; with +0x1E0 the third-person
    // puppet's and the weapon's depth ranges off (vt+0x14C(0, 1)); the player camera's first person
    // (0x101935F0(1), the sniper's and the scanner's); the camera out of the game player's slot 1
    // (0x1019A7C0(1, 0)) and the views laid out again; the worlds' post-process modifiers
    // 0xCB..0xCD off; the controller's action set 0 (0x10196A90(0), every mode)
    (void)dt;
    if (currentType_ == kModeScanner) {
        PlayableActor* actor = player_ ? player_->actor : nullptr;
        if (actor && actor->camera()) actor->camera()->firstPersonRequest(true);  // 0x101935F0(1)
        if (player_) player_->cameraSet(1, nullptr);
        if (ViewportManager* views = ViewportManager::instance()) views->layout();
    }

    if (currentType_ == kModeSniper) {
        // 0x101D74B0: the paired voice-kit item 0x13 on closing.
        if (player_ && player_->actor) {
            SoundInstanceList list{{0}, 0};
            player_->actor->playSound(kSniperCloseVoiceItem, list, -1, -1, 1);
        }

        scopeEnd();
        PlayableActor* actor = player_ ? player_->actor : nullptr;
        if (thirdDepth_ && actor) {
            Puppet* thirdPuppet = actor->puppet() ? actor->puppet()->puppetOfKind(kPuppetKindThirdPerson) : nullptr;
            if (thirdPuppet) thirdPuppet->depthRangeSet(false, true);

            if (Weapon_Entity* weapon = actor->weaponInHand()) {
                Puppet* weaponPuppet =
                    weapon->puppet() ? weapon->puppet()->puppetOfKind(kPuppetKindThirdPerson) : nullptr;
                if (weaponPuppet) weaponPuppet->depthRangeSet(false, true);
            }

            thirdDepth_ = false;
        }

        if (actor && actor->camera()) actor->camera()->firstPersonRequest(true);  // 0x101935F0(1)
        if (player_) player_->cameraSet(1, nullptr);
        if (ViewportManager* views = ViewportManager::instance()) views->layout();
    }

    if (controller_) controller_->actionSetSet(0);  // 0x10196A90(0)
    flags_ |= 1;  // base phase done

    // The worlds' modifiers 0xCB..0xCD of class 0x28 off (WOR_MDFGetByID, MDF_ControlApplySet)
    for (i64 id : {kPostProcessModifierOrdinaryView, kPostProcessModifierScanner, kPostProcessModifierThird}) {
        if (MDF* modifier = g_AIFunctionTable->WOR_MDFGetByID(kPostProcessModifierClass, id))
            g_AIFunctionTable->MDF_ControlApplySet(modifier, 0);
    }

    if (currentType_ == kModeScanner) scannerClosing();
}

void APPAim::sightViews() {
    if (inHand()) return;  // view 0 is still the player's

    // 0x101D8090: the sniper's, and the scanner's before its time on counts (+0x3A0 ≤ 0)
    if (!(currentType_ == kModeSniper || (scanTime_ <= 0.0f && currentType_ == kModeScanner)) || !player_ ||
        !player_->actor)
        return;

    PlayableActor& actor = *player_->actor;
    Puppet* mainPuppet = actor.puppet() ? actor.puppet()->puppetOfKind(0) : nullptr;  // vt+0x94(0)
    if (!mainPuppet) return;

    actor.viewportSet(mainPuppet->viewportMask() & ~1u, kActorViewsMask);  // vt+0x154, the actor's vt+0xA0
    if (currentType_ != kModeSniper || thirdDepth_ || mainPuppet->kind() != kPuppetKindThirdPerson) return;

    Weapon_Entity* weapon = actor.weaponInHand();  // vt+0x1D4
    Puppet* weaponPuppet =
        weapon && weapon->puppet() ? weapon->puppet()->puppetOfKind(kPuppetKindThirdPerson) : nullptr;

    if (!weaponPuppet) return;

    mainPuppet->depthRangeSet(true, true);  // vt+0x14C(1, 1)
    weaponPuppet->depthRangeSet(true, true);
    thirdDepth_ = true;
}

void APPAim::scopeEvent(bool shown) {
    // 0x101D6100 / 0x101DD0F0: player 4's HUD.fir gets displayScopeEvent("1"/"0").
    scopeShown_ = shown;
    if (!g_FIRe_FIRe_Interface) return;
    const char* arg = shown ? "1" : "0";
    g_FIRe_FIRe_Interface->eventCall(kGamePadHudPlayer, "displayScopeEvent", 1, &arg);
}

void APPAim::scopeEnd() {
    if (scopeShown_) scopeEvent(false);
    if (ironSight_) {
        g_AIFunctionTable->OBJ_ControlRenderSet(ironSight_, 0);
        ironSight_ = nullptr;
    }

    scopeOpened_ = false;
}

OBJ* APPAim::scannerObject() const {
    // (the reference's object, 0x1001E210; the kit's object the world runs)
    return m_scannerObject && g_ai_EngineInterface ? g_ai_EngineInterface->kitObjectGet(m_scannerObject) : nullptr;
}

std::string APPAim::text(i32 bank, i32 rank) {
    // 0x101DB0E0: the players list's m_LocalizationMenuBank (+0x1000) as the owner (0x10010D10 with
    // the file `bank`, the entry `rank`, the sub-entry 0)
    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct label;
    label.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    label.txtRank = bank;
    label.txdRank = rank;
    label.subRank = 0;

    return label.text();
}

std::string APPAim::itemName(i32 type, bool matchup) const {
    // 0x101DACA0: the first entry of the type
    for (const Entry& entry : m_scannedItems) {
        if (entry.type == type) return text(0, entry.rank);
    }

    if (matchup) {
        // 0x101D56A0: the first matchup of the item type, its scanner pickable type's name (0x101DB050
        // without its own matchup)
        for (const Matchup& pairing : m_matchupScannerInventory) {
            if (pairing.inventoryItemType == type) return entityName(pairing.scannerPickableType, false);
        }
    }

    return "UNKNOWN SCANNED ITEM !!!";
}

std::string APPAim::entityName(i32 type, bool matchup) const {
    // 0x101DB050: the first entry of the type
    for (const Entry& entry : m_scannedEntities) {
        if (entry.type == type) return text(0, entry.rank);
    }

    if (matchup) {
        // 0x101D5E80: the first matchup of the scanner type, its item's name (0x101DACA0 without its
        // own matchup)
        i32 item = -1;
        if (matchupItem(type, &item)) return itemName(item, false);
    }

    return "UNKNOWN SCANNED ENTITY !!!";
}

// rabbids::APPAim's view, the sniper's (mode 1) and the scanner's (mode 3) camera: its base at the
// opening (0x101D6CF0's common part) and its turn each shown frame (0x101D6100). docs/gameplay/
// firearms.md 8.8, docs/gameplay/scanner.md 3.
void APPAim::viewOpen() {
    // 0x101D6CF0's common part, once an activation (+0x55C's 2): the player camera's matrix (its
    // view object, vt+0x54 -> vt+0x3C) as the base (+0x2BC) and as the object's (vt+0x40); the yaw
    // (+0x2B4) 0, the pitch (+0x2B0) the actor's puppet's (vt+0x94(0)'s vt+0x104); the base levelled
    // by it (its Y and Z turned by −pitch); the base's offset (+0x2FC) from the player's position
    // (0x1019A150). [I] Not mirrored: the command to the actor's puppet at its own position before it
    // (0x1025B880)
#pragma clang fp contract(off)
    if (!player_ || !player_->camera() || !player_->camera()->viewObject()) return;
    player_->camera()->viewObject()->matrixGetM44(&viewBase_);
    if (object) object->matrixSetM44(&viewBase_);
    viewYaw_ = 0.0f;
    const PlayableActor* actor = player_->actor;
    const HumanPuppet* puppet = actor ? actor->puppet() : nullptr;
    viewPitch_ = puppet ? puppet->pitch() : 0.0f;
    viewTurnPitch(viewBase_, -viewPitch_);
    const Gear::Vec3 position = actor && actor->object ? actor->object->posGet() : Gear::Vec3{};
    viewOffset_ = {viewBase_.m[12] - position.x, viewBase_.m[13] - position.y, viewBase_.m[14] - position.z};
}

void APPAim::viewUpdate(f32 dt) {
    // 0x101D6100. The look: with the look action on in the input map's current page (0x1000A7B0:
    // the sniper's 0x107 in page 1, which its opening selects, 0x10196A90(1); the others' 0x11 in
    // page 0), the controller's look this frame (+0x198 / +0x19C, 0x100EFA70) by
    // m_Pad_CoefRotationFromAimView_SniperInZoom2 / 4 (+0xE4 / +0xE8, by the zoom, +0x55C bit 0) or
    // _Scanner (+0xE0), whole (the factor 1). Else the GamePad's gyro (the input map's +0x2CF8 /
    // +0x2CFC, 0x101989F0: the DRC's only; doubled, smoothed over m_Gyro_*ValueMaxStore_ForSmooth
    // samples, by m_Gyro_* and dt or m_Coef_RotationAngleCamera): [I] not mirrored, the pages
    // aren't (the PC's look action is taken as on, docs/deviations.md T81)
#pragma clang fp contract(off)
    if (!player_ || !object) return;
    const PlayableActor* actor = player_->actor;
    const Gear::Vec2 look = actor ? actor->controller().look() : Gear::Vec2{};
    f32 coefficient = 1.0f;  // (the binoculars', mode 2: the look unscaled)

    if (currentType_ == kModeSniper)
        coefficient =
            zoomAtMin_ ? m_Pad_CoefRotationFromAimView_SniperInZoom2 : m_Pad_CoefRotationFromAimView_SniperInZoom4;
    else if (currentType_ == kModeScanner)
        coefficient = m_Pad_CoefRotationFromAimView_Scanner;
    const f32 dYaw = coefficient * (look.x * -1.0f);
    const f32 dPitch = coefficient * look.y;

    // The base at the player's position with its offset
    const Gear::Vec3 position = actor && actor->object ? actor->object->posGet() : Gear::Vec3{};
    viewBase_.m[12] = position.x + viewOffset_.x;
    viewBase_.m[13] = position.y + viewOffset_.y;
    viewBase_.m[14] = position.z + viewOffset_.z;
    Gear::Mat4 turned = viewBase_;

    // The yaw, the scanner's unlimited, else within m_MaxHorizontalAngle (+0x138); the pitch within
    // m_MaxVerticalAngle (+0x134). The base turns by this frame's angles before their limits; the
    // limited ones are kept
    const f32 yaw = viewYaw_ - 1.0f * dYaw;
    const f32 yawLimit = m_MaxHorizontalAngle * kDegreesToRadians;
    if (currentType_ == kModeScanner || std::fabs(yaw) < yawLimit)
        viewYaw_ = yaw;
    else
        viewYaw_ = (yaw < 0.0f ? -1.0f : 1.0f) * yawLimit;
    viewTurnYaw(turned, yaw);

    const f32 pitch = 1.0f * dPitch + viewPitch_;
    const f32 pitchLimit = m_MaxVerticalAngle * kDegreesToRadians;
    if (std::fabs(pitch) < pitchLimit)
        viewPitch_ = pitch;
    else
        viewPitch_ = (pitch < 0.0f ? -1.0f : 1.0f) * pitchLimit;
    viewTurnPitch(turned, pitch);

    recoilKick(dt, turned);  // 0x101DCDE0
    if (currentType_ == kModeScanner) {
        // The scanner's at the actor's puppet's head (vt+0x94(0)'s vt+0xF0; without one the base's
        // position) 0.17 m along the sight
        Gear::Vec3 head{turned.m[12], turned.m[13], turned.m[14]};
        if (actor) head = actor->eye();
        turned.m[12] = turned.m[4] * kScannerViewForward + head.x;
        turned.m[13] = head.y + turned.m[5] * kScannerViewForward;
        turned.m[14] = head.z + turned.m[6] * kScannerViewForward;
    } else if (currentType_ == kModeSniper && ironSight_) {
        // The sniper's iron sight: the view's matrix offset along its Y axis by +0x280, interpolated
        // from m_Model_OffsetY_MinZoom / MaxZoom by 0x101D7A80's zoom fraction
        Gear::Mat4 sight = turned;
        const f32 minZoom = std::ldexp(1.0f, -zoomMin_);
        const f32 maxZoom = std::ldexp(1.0f, -zoomMax_);
        const f32 fraction = minZoom != maxZoom ? (minZoom - zoom_) / (minZoom - maxZoom) : 0.0f;
        const f32 offset = modelOffsetMin_ + (modelOffsetMax_ - modelOffsetMin_) * fraction;

        sight.m[12] = offset * turned.m[4] + turned.m[12];
        sight.m[13] = turned.m[13] + turned.m[5] * offset;
        sight.m[14] = turned.m[14] + turned.m[6] * offset;
        ironSight_->matrixSetM44(&sight);
        g_AIFunctionTable->OBJ_ControlRenderSet(ironSight_, 1);
        g_AIFunctionTable->OBJ_SetViewportVisibility(ironSight_, 1, 0);
    }

    view_ = turned;  // +0x1EC
    object->matrixSetM44(&turned);  // (the object's vt+0x40)
}

void APPAim::recoilKick(f32 dt, Gear::Mat4& matrix) {
    // 0x101DCDE0
#pragma clang fp contract(off)
    if (!recoilOn_ || !m_AimSniper_RecoilShoot) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    const f32 kickTime = recoilTime_;
    if (ai.MTH_FloatCurveMaxXGet(m_AimSniper_RecoilShoot) < kickTime) {
        recoilTime_ = 0.0f;
        recoilOn_ = false;
        return;
    }

    const Gear::Vec3 y{matrix.m[4], matrix.m[5], matrix.m[6]};
    const Gear::Vec3 x{matrix.m[0], matrix.m[1], matrix.m[2]};
    f32 kick = ai.MTH_FloatCurve(m_AimSniper_RecoilShoot, kickTime);  // 0x10011490

    if (!zoomAtMin_) kick = kick * 0.5f;  // (+0x55C bit 0 clear: the second zoom)
    const Gear::Vec3 lifted{0.0f * kick + y.x, 0.0f * kick + y.y, 1.0f * kick + y.z};
    viewTurnPitch(matrix, signedAngle(y, lifted, x));  // 0x10300540 about X
    recoilTime_ = dt + recoilTime_;
}

void APPAim::viewTurnYaw(Gear::Mat4& matrix, f32 angle) {
    // 0x101D6100: the X, Y and Z rows' x and y turned by the angle about Z
#pragma clang fp contract(off)
    const f32 cosine = std::cos(angle);
    const f32 sine = std::sin(angle);
    for (int row = 0; row < 3; row++) {
        f32* values = &matrix.m[row * 4];
        const f32 x = values[0];
        const f32 y = values[1];

        values[1] = cosine * y + x * sine;
        values[0] = x * cosine - sine * y;
    }
}

void APPAim::viewTurnPitch(Gear::Mat4& matrix, f32 angle) {
    // 0x101D6100 / 0x101D6CF0: the Y row turned toward Z by the angle (Y c + Z s, Z c − Y s)
#pragma clang fp contract(off)
    const f32 cosine = std::cos(angle);
    const f32 sine = std::sin(angle);
    for (int i = 0; i < 3; i++) {
        const f32 y = matrix.m[4 + i];
        const f32 z = matrix.m[8 + i];
        matrix.m[4 + i] = sine * z + y * cosine;
        matrix.m[8 + i] = cosine * z - y * sine;
    }
}

}  // namespace Rabbids
