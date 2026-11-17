// rabbids::MiniMap's life, its on and off and its update (docs/gameplay/minimap.md 3).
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

namespace Rabbids {

namespace {

i32 hasUsedSonar(ai::Model* m, const reflx::MethodParams*) {
    // 0x101E7100 -> 0x101EC230
    const auto* map = dynamic_cast<const MiniMap*>(m);
    return map && map->sonarUsedRecently() ? 1 : 0;
}

reflx::Method g_methods[] = {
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
    for (size_t i = 0, n = values.arraySize("m_AreaTextNameToOasis"); i < n; i++) {
        const reflx::View e = values.element("m_AreaTextNameToOasis", i);
        m_AreaTextNameToOasis.push_back(
            {e.i32Field("m_nameEnumValue").value_or(0), e.i32Field("m_OasisId").value_or(0)});
    }

    static const char* kExits[8] = {"dps_minimap_sortie1",      "dps_minimap_text_sortie1", "dps_minimap_sortie2",
                                    "dps_minimap_text_sortie2", "dps_minimap_sortie3",      "dps_minimap_text_sortie3",
                                    "dps_minimap_sortie4",      "dps_minimap_text_sortie4"};

    for (size_t i = 0; i < 8; i++) exits_[i] = std::make_unique<HudElement>(kExits[i], 7);  // 0x101252B0
    touchRectsReset();  // 0x101EB830 (+0x444 cleared before it)
}

MiniMap::~MiniMap() {
    // 0x101E7870: with a controller, the trust question's zones given back (0x101E8560)
    trustZonesFree();
}

void MiniMap::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

CAM_BaseCamera* MiniMap::camera() const {
    // 0x1001AE70 on its object
    return object ? instanceOf<CAM_BaseCamera>(object) : nullptr;
}

void MiniMap::reset() {
    // 0x101EE830
    DRCApplication::reset();  // 0x101CF890
    shown_ = false;              // (the base's +0xC4)
    visibleSet(true);            // 0x101E85B0(1)
}

void MiniMap::init() {
    // 0x101EDDC0
    state_ &= ~0x20000u;
    flags_ &= ~2u;
    on_ = false;
    zone1_ = zone2_ = PlayerManager::kZones;
    trustZones_[0] = trustZones_[1] = PlayerManager::kZones;
    shown_ = false;

    // (The floors' reveal lists, +0x268 and +0x258, emptied by the reset 0x101EDDC0: nothing in the DLL ever
    // puts an entry in them, T220 (1))
    renderParams_ = nullptr;
    touchRectsReset();  // 0x101EB830
    state_ &= ~0x800u;
    greenAlpha_ = 1;
    sonarCycle_ = 0;
    sonarTime_ = 0;
    sonarUsedTime_ = 0;
    blackShown_ = false;
    floorIndex_ = hubFloorIndex_ = 0x29A;
    floorId_ = -1;
    floorsDirty_ = false;
    floorObjectives_ = {};
    exitCount_ = 0;
    touched_ = false;
}

void MiniMap::start() {
    // 0x101EDC20
    if (!(flags_ & 2)) flags_ = (flags_ & ~2u) | (ready() ? 2u : 0u);  // vt+0x80

    // The game player's camera slot 1's camera kept (+0x1E0: its object's reference, 0x1000B810), its own
    // put there. [I] The DLL reads the game player (+0x98) without a test: none here leaves the slots
    savedCamera_ = player_ ? player_->cameras[1] : nullptr;
    if (player_) player_->cameraSet(1, camera());  // 0x1001AE70, 0x1019A7C0
    lastPlayer_ = playerPos();

    // Above it by m_cameraDistanceClose (DAT_1035C0E8: (0, 0, 1)), its sight −DAT_1035C0DC (0, −1, 0)
    // and its banking DAT_1035C0E8
    const Gear::Vec3 pos{lastPlayer_.x + 0.0f * m_cameraDistanceClose, lastPlayer_.y + 0.0f * m_cameraDistanceClose,
                         lastPlayer_.z + 1.0f * m_cameraDistanceClose};
    object->posSet(&pos);  // vt+0x1C
    const Gear::Vec3 sight{-0.0f, -1.0f, -0.0f}, banking{0.0f, 0.0f, 1.0f};
    object->sightBankingSet(&sight, &banking);  // vt+0x30
    state_ &= ~4u;
    dotsInRadius_ = 0;
}

void MiniMap::activeSet(bool on) {
    // 0x101EBEF0
    DRCApplication::activeSet(on);  // 0x101CF350
    if (!(flags_ & 2)) flags_ = (flags_ & ~2u) | (ready() ? 2u : 0u);
    PlayerManager* pm = PlayerManager::instance();  // (the controller, +0xA0)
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
                if (pm) pm->zoneRemove(zone1_);  // 0x10196BE0
                zone1_ = PlayerManager::kZones;
            }

            if (zone2_ != PlayerManager::kZones) {
                if (pm) pm->zoneRemove(zone2_);
                zone2_ = PlayerManager::kZones;
            }
        }

        if (popupShown_) popupClose();  // 0x101EB770
    } else {
        if (!shown_) {
            // Its touch zones (0x10196AF0): (0.87, 0.8)-(1, 1) and (0.35, 0)-(0.65, 0.15); shown; the
            // manager's elements laid out for it (0x102AF880)
            if (zone1_ != PlayerManager::kZones) {
                if (pm) pm->zoneRemove(zone1_);
                zone1_ = PlayerManager::kZones;
            }

            zone1_ = pm ? pm->zoneAdd(0.87f, 0.8f, 1.0f, 1.0f) : PlayerManager::kZones;
            if (zone2_ != PlayerManager::kZones) {
                if (pm) pm->zoneRemove(zone2_);
                zone2_ = PlayerManager::kZones;
            }

            zone2_ = pm ? pm->zoneAdd(0.35f, 0.0f, 0.65f, 0.15f) : PlayerManager::kZones;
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

    state_ = (state_ & ~4u) | (on ? 4u : 0u);
}

bool MiniMap::ready() {
    // 0x101EB950
    DRCApplication::ready();  // 0x101CF0B0
    state_ |= 8;
    soundKit_.init(object);  // 0x10039B30 (its own list +0x2BC untracked, 0x10039B10)
    iconsForget();           // 0x101E8260
    soundTimer_ = 0;
    if (!black_) {
        black_ = std::make_unique<HudElement>("dps_blackMiniMap", 7);  // PTR_u_dps_blackMiniMap_10359EB0
        black_->elementCreate();                                          // vt+0x14
    }

    newDot_ = false;
    for (auto& e : exits_) e->elementCreate();

    // Visible unless the AI manager's game manager's HUD gauges are hidden (0x10288C10)
    const GameManager* gm = GameManager::instance();
    visibleSet(!gm || gm->hudGaugesShown());  // 0x101E85B0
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
        black_ = std::make_unique<HudElement>("dps_blackMiniMap", 7);
        black_->elementCreate();
    }

    minimapLog(13, object, visible ? 1 : 0);  // (tools)
    const AppInventory* inv = manager_ ? manager_->inventory() : nullptr;
    if (0 < m_DRCUpgradeLevel && !(inv && inv->naked())) {  // 0x102ABDB0
        blackShown_ = !visible;
        return;
    }

    blackShown_ = true;
    black_->visibleSet(true);
    black_->update(g_AIFunctionTable->TIME_GetDT());
}

void MiniMap::levelRead() {
    // 0x101EDA10: the players list's game player 0 (0x102DBCF0, +0x10C8) and the manager
    PlayerManager* pm = PlayerManager::instance();
    Player* p = pm && pm->slotActive(0) ? pm->player(0) : nullptr;
    if (!p || !manager_) return;
    m_DRCUpgradeLevel = p->drcLevel;  // 0x1019A070
    if (m_DRCUpgradeLevel < 3) {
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

    const AppInventory* inv = manager_->inventory();
    blackShown_ = !(m_DRCUpgradeLevel != 0 && !(inv && inv->naked()));
}

void MiniMap::iconsForget() {
    // 0x101E8260
    dots_.clear();
    if (player_)
        if (HudDrc* hud = hudDrc()) {
            for (u32 i = u32(markerIcons_.size()); i != 0; i--) HudDrc::itemRemove(i - 1);         // 0x1012AE60

            // 0x1012AEB0
            for (u32 i = u32(objectiveIcons_.size()); i != 0; i--) HudDrc::objectiveRemove(i - 1, false);
            for (u32 i = u32(arrowIcons_.size()); i != 0; i--) HudDrc::objectiveRemove(i - 1, true);
            for (HudElement* e : {hud->buttonSonar(), hud->buttonSonarGauge()}) {
                if (!e) continue;
                e->visibleSet(false);  // 0x10098A80(0)
                if (e->frame() != 1 || (e->flags() & 4)) {
                    e->frameSet(1);
                    e->flagsSet((e->flags() & ~4u) | 8u);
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
    trustRects_[3] = {0.7f, 0.65f, 0.0f};  // +0x330
    state_ |= 0x100000;
    trustText_ = {trustRects_[3].x, trustRects_[3].y - 0.1f, trustRects_[3].z};  // +0x33C
    trustRects_[0] = {0.65f, 0.9f, 0.0f};  // +0x30C
    trustRects_[1] = {0.75f, 0.9f, 0.0f};  // +0x318
    trustRects_[2] = {0.85f, 0.9f, 0.0f};  // +0x324
    trustSize_ = 0.08f;                    // +0x348
    trustReset();                          // 0x101EBE60
}

void MiniMap::popupClose() {
    // 0x101EB770
    if (!popupShown_) return;
    if (HudDrc* hud = hudDrc()) {
        HudDrc::popupDisplay(false, "", 0, "", 2, "", 2, "", 2, "", 2);  // 0x1012A140 (DAT_103191A0: L"")
        if (HudElement* popup = hud->minimapPopup()) popup->visibleSet(false);
    }

    popupShown_ = false;
    popupObject_ = nullptr;
}

void MiniMap::update(f32 dt) {
    // 0x101EDF30
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    DRCManager* drc = manager_;
    const GameFlow* flow = GameFlow::instance();
    const u32 gf = flow ? flow->flags() : 0;  // (the universe's +0x10CC's +0x84)

    // The picture in picture (the game player's +0x27, 0x1019A900): on, the inventory not naked
    // (0x102ABDB0), the Prepper pad held or the game flags' bit 6 (0x102AC040), the flow in play (1)
    // without its life ended (+0x14), the pause (0x10), 8, FIRe's video players (+0x2C 0x240) nor the
    // cinematic camera (0x200)
    bool pip = false;
    if (on_ && drc && flow) {
        const AppInventory* inv = drc->inventory();
        const bool naked = inv && inv->naked();
        const bool padHeld = (gf & 0x40) || drc->hasPrepperPad();

        pip = !naked && padHeld && (gf & 1) && !flow->lifeEnded() && !(gf & 0x10) && !(gf & 8) &&
              flow->firePlayers() != 0x240 && !(gf & 0x200);
    }

    if (player_) player_->minimapShownSet(pip);
    if (!player_ || !player_->minimapShown) return;  // 0x1019A380
    cameraBanking_ = object->bankingGet();  // (vt+0x34)
    levelRead();                               // 0x101EDA10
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
    renderParams_ = ai.WOR_MDFGetByID(0x28, 0x76);  // the worlds' MiniMap.rdp

    // On, or the manager's GamePad touch requests (+0x629 / +0x628: [I] never), or the inventory shown
    // (0x102ABDD0). Jammed: the manager's jamming mask this frame (+0x670)
    const bool inventoryShown = drc && drc->inventoryShown();
    if (on_ || inventoryShown) {
        const bool jammed = drc && drc->jamMask() != 0;
        if (!jammed) {
            if (!(drc && drc->inventoryShown())) cameraUpdate(dt);  // 0x101EC570
            trustUpdate(dt);                                          // 0x101ECB50
        }

        markerIconsUsed_ = field374_ = markersCount_ = 0;

        // 0x80000: the minimap current (0x102ABD10(0xB)) without a request (0x102ABF40); 0x40000: that or
        // the inventory shown
        const bool current = drc && drc->current() == DRCManager::kMiniMap && !drc->requestPending();
        state_ = (state_ & ~0x80000u) | (current ? 0x80000u : 0u);
        const bool icons = (state_ & 0x80000) || (drc && drc->inventoryShown());
        state_ = (state_ & ~0x40000u) | (icons ? 0x40000u : 0u);
        sonarUpdate(dt);  // 0x101ECBE0
        if (!jammed) {
            sonarSound(dt);  // 0x101ED8F0
            if (!(gf & 0x10) && !(gf & 0x100)) {
                if (0.1f < onTime_) {
                    objectivesUpdate(dt);  // 0x101E9F10
                    playerUpdate();        // 0x101EAF60
                    doorsUpdate(dt);       // 0x101E91D0
                    markersUpdate(dt);     // 0x101E9450
                    trustDraw();           // 0x101E98E0
                    floorsUpdate();        // 0x101E9990
                    dangersUpdate(dt);     // 0x101E8BB0
                    exitsUpdate();         // 0x101E86E0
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

    for (auto& e : exits_) e->update(dt);  // vt+0x10
}

}  // namespace Rabbids
