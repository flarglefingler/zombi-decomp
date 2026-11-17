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

namespace Rabbids {

namespace {
std::vector<std::pair<i32, i32>> pairs(const reflx::View& values, const char* list, const char* first,
                                       const char* second) {
    std::vector<std::pair<i32, i32>> out;
    for (size_t i = 0, n = values.arraySize(list); i < n; i++) {
        const reflx::View e = values.element(list, i);
        out.emplace_back(e.i32Field(first).value_or(-1), e.i32Field(second).value_or(-1));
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

    // 0x101D4900 makes both player-4 FIRe elements for the sniper's two zoom indicators.
    zoom2Hud_ = std::make_unique<HudElement>("dps_sniper_x2", 4);
    zoom4Hud_ = std::make_unique<HudElement>("dps_sniper_x4", 4);

    // 0x101DD630's lists (s_scannedEntity {m_scannerPickableType, m_oasisRank}, s_scannedItem
    // {m_InventoryItemType, m_oasisRank}, s_matchup_ScannerPickable_InventoryItem
    // {m_scannerPickableType, m_InventoryItemType}); the scanner's own fields aren't read
    for (auto [t, r] : pairs(values, "m_scannedEntities", "m_scannerPickableType", "m_oasisRank"))
        m_scannedEntities.push_back({t, r});
    for (auto [t, r] : pairs(values, "m_scannedItems", "m_InventoryItemType", "m_oasisRank"))
        m_scannedItems.push_back({t, r});
    for (auto [s, t] : pairs(values, "m_matchupScannerInventory", "m_scannerPickableType", "m_InventoryItemType"))
        m_matchupScannerInventory.push_back({s, t});
    for (size_t i = 0, n = values.arraySize("m_scannedBlockers"); i < n; i++) {
        const reflx::View e = values.element("m_scannedBlockers", i);
        m_scannedBlockers.push_back({e.i32Field("m_blockerType").value_or(-1),
                                     e.i32Field("m_unblockerType").value_or(-1),
                                     e.i32Field("m_helpOasisRank").value_or(-1)});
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
    if (currentType_ == 3) {
        // The texts to load again (+0x4AC), the blue light's lists emptied (+0x3A8, +0x3B4), +0x3C4 −1;
        // the blue light's flares (VFX_BlueLight_Third(_Flare).obj 5800B3D0 / 5800B3D6) resolved and
        // hidden
        texts_.clear();
        for (u32 key : {kBlueFlare, kBlueFlare2})
            if (OBJ* f = blueFlare(key)) g_AIFunctionTable->OBJ_ControlRenderSet(f, 0);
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
        if (currentType_ == 3) scanUpdate(dt);
    }

    if (currentType_ == 1 && on_ && g_AIFunctionTable) {
        if (g_AIFunctionTable->IO_MouseButtonJustPressed(8)) zoomAtMin_ = false;
        if (g_AIFunctionTable->IO_MouseButtonJustPressed(16)) zoomAtMin_ = true;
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
    if (currentType_ == 1) return "AIM";
    if (currentType_ == 2) return "BINOCULAR";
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

    if (currentType_ == 3) {
        scannerActiveSet(on);

        // Off: the closing phase at once (vt+0xA0(0) -> vt+0x94, 0x101D74B0)
        if (!on) closingStart(0.0f);
        return;
    }

    if (currentType_ != 1) return;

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
    return currentType_ == 2;
}

void APPAim::openingPhase(f32 dt) {
    // 0x101D6CF0: mode 1 installs this object's CAM_BaseCamera in the game player's camera slot 1
    // (0x1019A7C0) with the zoom +0x2B8 and context 6, which the views manager puts in the TV's view
    // 0 in place of the player's camera (0x102DFD80, its m_DisplayTarget 1 forced to 0; docs/
    // player.md, Camera, The views); the starting zoom is 2^-m_Zoom_MinZoom.
    if (currentType_ == 3) {
        scannerOpening();
        shownStart(dt);  // vt+0x98
        return;
    }

    if (currentType_ != 1 || !player_ || !player_->camera()) return;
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
            player_->actor->playSound(0x12, list, -1, -1, 1);
        }

        // The player camera's third person (the actor's vt+0x12C's camera, 0x10193630(0): its
        // context 1, which the puppets' set-up turns into the third-person puppet; docs/player.md,
        // The swap). [I] Not mirrored: the game flags' 0xA5 (0x101A0850)
        if (player_->actor && player_->actor->camera()) player_->actor->camera()->thirdPersonRequest(0);
        camera_ = instanceOf<CAM_BaseCamera>(object);  // 0x1001AE70
        player_->cameraSet(1, camera_);
        if (camera_) camera_->zoom = openingZoom_;
        if (ViewportManager* views = ViewportManager::instance()) views->layout();
        if (camera_) camera_->CAM_BaseCamera::contextSet(6);  // 0x10190A00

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
    if (currentType_ == 3) {
        sightViews();  // 0x101D8090
        viewUpdate(dt);  // 0x101D6100

        // 0x101D7A80: the zoom m_ScannerFocal (+0x2B8), the game player's camera slot 1's +0x34
        openingZoom_ = m_ScannerFocal;
        if (player_ && player_->cameras[1]) player_->cameras[1]->zoom = m_ScannerFocal;
        return;
    }

    if (currentType_ != 1) return;
    sightViews();  // 0x101D8090
    viewUpdate(dt);  // 0x101D6100
    scopeZoomUpdate();
    if (!scopeShown_) scopeEvent(true);
}

void APPAim::scopeZoomUpdate() {
    // 0x101D7A80, mode 1: bit 0 at +0x55C selects the min zoom endpoint. Its inverse branch
    // approaches the max endpoint by 70% of the remaining distance per shown frame; min uses 30%.
    const f32 min = std::ldexp(1.0f, -zoomMin_), max = std::ldexp(1.0f, -zoomMax_);
    zoom_ = zoomAtMin_ ? zoom_ + (min - zoom_) * 0.3f : max + (zoom_ - max) * 0.7f;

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
    if (currentType_ == 3) {
        PlayableActor* a = player_ ? player_->actor : nullptr;
        if (a && a->camera()) a->camera()->firstPersonRequest(true);  // 0x101935F0(1)
        if (player_) player_->cameraSet(1, nullptr);
        if (ViewportManager* views = ViewportManager::instance()) views->layout();
    }

    if (currentType_ == 1) {
        // 0x101D74B0: the paired voice-kit item 0x13 on closing.
        if (player_ && player_->actor) {
            SoundInstanceList list{{0}, 0};
            player_->actor->playSound(0x13, list, -1, -1, 1);
        }

        scopeEnd();
        PlayableActor* a = player_ ? player_->actor : nullptr;
        if (thirdDepth_ && a) {
            if (Puppet* p = a->puppet() ? a->puppet()->puppetOfKind(2) : nullptr) p->depthRangeSet(false, true);
            if (Weapon_Entity* w = a->weaponInHand())
                if (Puppet* wp = w->puppet() ? w->puppet()->puppetOfKind(2) : nullptr) wp->depthRangeSet(false, true);
            thirdDepth_ = false;
        }

        if (a && a->camera()) a->camera()->firstPersonRequest(true);  // 0x101935F0(1)
        if (player_) player_->cameraSet(1, nullptr);
        if (ViewportManager* views = ViewportManager::instance()) views->layout();
    }

    if (controller_) controller_->actionSetSet(0);  // 0x10196A90(0)
    flags_ |= 1;  // base phase done

    // The worlds' modifiers 0xCB..0xCD of class 0x28 off (WOR_MDFGetByID, MDF_ControlApplySet)
    for (i64 id : {0xCB, 0xCC, 0xCD})
        if (MDF* m = g_AIFunctionTable->WOR_MDFGetByID(0x28, id)) g_AIFunctionTable->MDF_ControlApplySet(m, 0);
    if (currentType_ == 3) scannerClosing();
}

void APPAim::sightViews() {
    // 0x101D8090: the sniper's, and the scanner's before its time on counts (+0x3A0 ≤ 0)
    if (!(currentType_ == 1 || (scanTime_ <= 0.0f && currentType_ == 3)) || !player_ || !player_->actor) return;
    PlayableActor& a = *player_->actor;
    Puppet* main = a.puppet() ? a.puppet()->puppetOfKind(0) : nullptr;  // vt+0x94(0)
    if (!main) return;
    a.viewportSet(main->viewportMask() & ~1u, 0xF);  // vt+0x154, the actor's vt+0xA0
    if (currentType_ != 1 || thirdDepth_ || main->kind() != 2) return;
    Weapon_Entity* w = a.weaponInHand();  // vt+0x1D4
    Puppet* wp = w && w->puppet() ? w->puppet()->puppetOfKind(2) : nullptr;
    if (!wp) return;
    main->depthRangeSet(true, true);  // vt+0x14C(1, 1)
    wp->depthRangeSet(true, true);
    thirdDepth_ = true;
}

void APPAim::scopeEvent(bool shown) {
    // 0x101D6100 / 0x101DD0F0: player 4's HUD.fir gets displayScopeEvent("1"/"0").
    scopeShown_ = shown;
    if (!g_FIRe_FIRe_Interface) return;
    const char* arg = shown ? "1" : "0";
    g_FIRe_FIRe_Interface->eventCall(4, "displayScopeEvent", 1, &arg);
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
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = bank;
    s.txdRank = rank;
    s.subRank = 0;

    return s.text();
}

std::string APPAim::itemName(i32 type, bool matchup) const {
    // 0x101DACA0: the first entry of the type
    for (const Entry& e : m_scannedItems)
        if (e.type == type) return text(0, e.rank);
    if (matchup) {
        // 0x101D56A0: the first matchup of the item type, its scanner pickable type's name (0x101DB050
        // without its own matchup)
        for (const Matchup& m : m_matchupScannerInventory)
            if (m.inventoryItemType == type) return entityName(m.scannerPickableType, false);
    }

    return "UNKNOWN SCANNED ITEM !!!";
}

std::string APPAim::entityName(i32 type, bool matchup) const {
    // 0x101DB050: the first entry of the type
    for (const Entry& e : m_scannedEntities)
        if (e.type == type) return text(0, e.rank);
    if (matchup) {
        // 0x101D5E80: the first matchup of the scanner type, its item's name (0x101DACA0 without its
        // own matchup)
        i32 item = -1;
        if (matchupItem(type, &item)) return itemName(item, false);
    }

    return "UNKNOWN SCANNED ENTITY !!!";
}

}  // namespace Rabbids
