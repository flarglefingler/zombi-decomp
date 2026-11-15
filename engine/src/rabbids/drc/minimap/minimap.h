#pragma once

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "abi/handles.h"
#include "gear/math.h"
#include "rabbids/drc/drc_application.h"
#include "rabbids/sound/sound_kit_player.h"
#include "rabbids/reflx/reflection.h"

// rabbids::MiniMap (hash 0xFC747EA2, 0x448 bytes, registration 0x101EE9D0 over
// rabbids::DRCApplication, factory 0x101EE9B0 -> 0x101E7130, vtables 0x1033B920 / 0x1033B9CC;
// DRC_AppMiniMap.obj, the DRC manager's application 11): the Prepper pad's map of the player's floor.
// Its object carries its camera (its second AI, a CAM_BaseCamera of context 2: the views manager's
// GamePad views, on PC the picture in picture at the TV's bottom right), which its update holds above
// the player looking down, the player's sight up; the floors' plans (rabbids::NavGeometryGhost) draw
// in it, and FIRe's player 7 (HUD_MENU_COMMANDER, screen 1) over it: the sonar's wave and dots, the
// objectives, the markers, the dangers, the exits, the player and the floors' indicator.
// docs/gameplay/minimap.md 3, 4.
namespace rabbids {

class zd_HudElement;
class zd_HudDrc;
class CAM_BaseCamera;
struct zd_SonarActor;

class MiniMap final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::MiniMap";
    static constexpr u32 kHash = 0xFC747EA2;

    // 0x101E7130 with the reflected fields (0x101EE9D0): the exits' elements (dps_minimap_sortie1..4
    // and their texts, player 7), the touch rectangles (0x101EB830), the run-time state
    explicit MiniMap(const reflx::View& values);
    // 0x101E7870: the trust question's touch zones given back; the elements freed
    ~MiniMap() override;
    // 0x101EE9D0's method: Test_HasUsedSonarSinceLessThanOneSecond (0x101E7100 -> 0x101EC230)
    static void methodsRegister();

    // vt+0x10 (0x101EE830): the base's reset (0x101CF890: +0xC4 cleared), then visible (0x101E85B0(1))
    void zd_Reset() override;
    // vt+0x14 (0x101EDDC0): off, not ready, its touch zones none (0x80), not shown, the save's floors'
    // reveal lists emptied, no render parameters, the touch rectangles (0x101EB830), no sonar running
    // (+0x1E8 1, +0x1EC, +0x2E4, +0x440 0), not black, the floors none (666, 666, −1), the objectives'
    // counts 0, no exit, not touched
    void zd_Init() override;
    // vt+0x18 (0x101EDC20): ready (vt+0x80, once); the game player's camera slot 1's camera kept (+0x1E0)
    // and its own (its object's CAM_BaseCamera, 0x1001AE70) put there (0x1019A7C0); the player's place
    // kept (+0x1FC); its object above it by m_cameraDistanceClose, looking along −Y with Z up (vt+0x1C,
    // vt+0x30); not on (+0x444's 4), no dot in the radius (+0x1F0)
    void zd_Start() override;
    // vt+0x1C (0x101EDF30, minimap.cpp)
    void zd_Update(f32 dt) override;
    // vt+0x68 (0x101EB720): "MINIMAP"
    std::string name() const override { return "MINIMAP"; }
    // vt+0x70 (0x101EBEF0, minimap.cpp)
    void activeSet(bool on) override;
    // vt+0x80 (0x101EB950, minimap.cpp)
    bool ready() override;

    // Test_HasUsedSonarSinceLessThanOneSecond (0x101EC230): the sonar used within the last second
    // (TIME_Get − +0x440 < 1)
    bool sonarUsedRecently() const;
    // +0x3E4: the player's floor's ID (0x101E9990)
    i32 floor() const { return floorId_; }
    // The picture in picture's camera: its object's CAM_BaseCamera (0x1001AE70)
    CAM_BaseCamera* camera() const;
    // 0x101E85B0 (its reset and readiness, a cinematic's start and end through the game manager
    // 0x10289660 / 0x10289730, Exec_MiniMap_VisibilitySet 0x100212F0): visible (+0x43C); the worlds'
    // MiniMap.rdp (+0x1DC: its fullscreen colour and vignette) applied while not; the level read
    // (0x101EDA10); with a level and the inventory not naked (0x102ABDB0) black (+0x1B4) while not
    // visible, else black with dps_blackMiniMap shown and updated
    void visibleSet(bool visible);
    // 0x101EDA10 (its update, its visibility, the game player's pad level 0x1019A390): with the players
    // list's game player 0 and the manager: the level (0x1019A070, +0x16C), the sonar's values by it
    // (below 3 the manual ones, else the automatic and +0x15C), black without a level or with the
    // inventory naked
    void levelRead();

    // The minimap's state the tools print (ZOMBI --headless --minimap)
    bool zd_Visible() const { return visible_; }
    bool zd_Black() const { return blackShown_; }
    u32 zd_DotCount() const { return u32(dots_.size()); }

    // 0x101EBAA0: an object shown on the minimap's floor (minimap_icons.cpp); the scanner's tags and
    // icons ask it too (0x101D5BD0, 0x101D5F30)
    bool shownOnFloor(zd_OBJ* object, i32 kind) const;

private:
    struct AreaTextOasis {
        i32 name = 0;   // m_nameEnumValue (+0)
        i32 oasis = 0;  // m_OasisId (+4): the menu bank's text file 9's entry
    };
    // A sonar dot (+0x2EC, 0x20 bytes, 0x101E7830): the object found, its sonar entry, within the radius,
    // where it was found, the time since, its icon's frame
    struct Dot {
        zd_OBJRef* object = nullptr;         // +0x00
        const zd_SonarActor* entry = nullptr; // +0x04
        bool shown = false;                  // +0x08: within the radius at the last update
        core::Vec3 position{};               // +0x0C
        f32 time = 0;                        // +0x18
        i32 frame = 0;                       // +0x1C: 6 a previous survivor, 7 a zombie, 0x19 another
    };
    struct Rect {
        f32 x = 0, y = 0, z = 0;
    };

    // --- minimap.cpp ---
    // 0x101E8260: the dots forgotten; with a game player and the HUD's GamePad part, its icons removed
    // (the markers' miniMap_%d, the objectives' miniMapObj_%d and the arrows' miniMapObjArrow_%d, last
    // first), the sonar's button and gauge hidden at frame 1, dps_minimap_popup hidden, the floors'
    // indicator reset (0x1012A920); the icons freed
    void iconsForget();
    // 0x101EB830: the trust question's rectangles (+0x30C..+0x348, +0x444's 0x100000) and 0x101EBE60
    void touchRectsReset();
    // 0x101EB770: the popup (+0x430) closed: DisplayPopUpMinimapEvent off (0x1012A140) and
    // dps_minimap_popup hidden
    void popupClose();
    // The HUD's GamePad part (the AI manager's game manager's HUD +0xD8), null without
    static zd_HudDrc* hudDrc();
    // 0x1019A150 / 0x1019A180: the game player's actor's object's position and sight (the zero vector
    // without an actor)
    core::Vec3 playerPos() const;
    core::Vec3 playerSight() const;

    // --- minimap_camera.cpp ---
    // 0x101EC570: the zoom (+0x444's 2, +0x1F8 over m_cameraZoomDuration) between the far (+0x444's 1
    // clear) and the close distance; the player's place and sight against the last (+0x1FC, +0x208): moved,
    // the popup closed; unplaced (+0x444's 8 clear) the camera stays where it is, moved by the touch's
    // scroll (+0x22C), until the player moves or turns; placed, above the player at the distance looking
    // down with the player's sight up, blended from where it was (+0x3C4, +0x3D0) over
    // m_cameraAutoRecalDuration (+0x3C0, m_cameraAutoRecalCurve) after it was left (+0x444's 0x10000)
    void cameraUpdate(f32 dt);

    // --- minimap_sonar.cpp ---
    // 0x101ECBE0: the sonar (minimap_sonar.cpp)
    void sonarUpdate(f32 dt);
    // 0x101EC160: a sonar starts (+0x444's 0x800, +0x2E4 0): its sounds 5 (and 0xF for the manual), the
    // next cycle (+0x1EC, back to 0 past 100), the counts cleared
    void sonarStart();
    // 0x101EC200: the sonar ends: its sound 6
    void sonarEnd();
    // 0x101ED8F0: a dot found (+0x250) and fewer than 16 sounds this cycle (+0x2F8): the sound by what was
    // found, 10 s apart (+0x308), on its object's sound kit (OBJ_MDFGet(object, 0x16), SND_Play)
    void sonarSound(f32 dt);
    // 0x101EB730: the dots' lifetime: the sonar's cycle (m_sonarDuration + m_sonarReloadDuration) with
    // m_sonarDotDisplayDuration_MatchCycle, else m_sonarDotDisplayDuration
    f32 dotLifetime() const;

    // --- minimap_icons.cpp ---
    // 0x101E9F10: the objectives' icons (miniMapObj_%d and, off the map, miniMapObjArrow_%d)
    void objectivesUpdate(f32 dt);
    // 0x101EAF60: the player (dps_player), or off the map its arrow (dps_playerArrow)
    void playerUpdate();
    // 0x101EB450: a point of view 1 kept within the map's ellipse (×2.5 of √(1.5·dy² + 2·dx²)) around
    // `centre`, kept to the screen or (`inner`) to 0.05..0.95, 0.2..0.95; its arrow's angle (π inside,
    // unless `arrow`); true inside
    bool ellipseClamp(const core::Vec3& point, core::Vec3* out, f32* angle, bool inner, const core::Vec3& centre,
                      bool arrow) const;

    // --- minimap_markers.cpp ---
    // 0x101E9450: the game manager's markers (+0x4D8) as icons
    void markersUpdate(f32 dt);
    // 0x101EC270: the next marker icon (+0x370), made (0x10129E40) when there are too few
    zd_HudElement* markerIcon();
    // 0x101EC3A0: a marker icon at an object (its sonar entry's place with one) + an offset, its frame,
    // scaled by the zoom
    bool markerIconPlace(zd_HudElement* icon, i32 frame, zd_OBJ* object, const core::Vec3& offset, f32 scale);
    // --- minimap_doors.cpp ---
    // 0x101E91D0: the players list's doors (+0x1114) as marker icons (MINI_MAP_ITEM's door frames), at
    // their middle, turned with them, on their floor
    void doorsUpdate(f32 dt);

    // --- minimap_dangers.cpp ---
    // 0x101E8BB0: the dangers' circles (miniMapDanger_%d)
    void dangersUpdate(f32 dt);

    // --- minimap_floors.cpp ---
    // 0x101E9990: the player's floor (+0x3DC, +0x3E4, its hub's +0x3E0); the objectives on each floor
    // (+0x3E8..+0x3FC); when they or the floors changed (the players list's +0x1194, +0x400), the HUD's
    // floors' indicator (setZMinimapEvent, setZMinimapObjectiveEvent)
    void floorsUpdate();

    // --- minimap_exits.cpp ---
    // 0x101E86E0: the first four area texts shown (0x101F1B50) on the floor (0x101EBAA0 kind 0xD) as the
    // exits (dps_minimap_sortieN at its place, its text in its alignment turned to its object's sight
    // against the camera's), the others hidden
    void exitsUpdate();

    // --- minimap_trust.cpp ---
    // 0x101ECB50: the online loot's trust question on the GamePad's touch, while asked (+0x444's
    // 0x100000 and 0x200000, +0x350) and its time (+0x34C) lasts, else closed (0x101EBE60). Nothing in
    // the DLL sets 0x200000: it's always closed
    void trustUpdate(f32 dt);
    // 0x101E98E0: its "+" and "−" (STR) while asked
    void trustDraw();
    // 0x101EBE60: closed (+0x444's 0x200000 and 0x400000, +0x350, +0x34C 5), its zones freed (0x101E8560)
    void trustReset();
    // 0x101E8560: the trust question's touch zones (+0x358, +0x35C) freed (0x10196BE0)
    void trustZonesFree();

    // Reflected (0x101EE9D0)
    u32 cameraKey_ = 0;                  // +0xD8 m_camera (DRC_CamMiniMap.obj)
    f32 distanceClose_ = 0;              // +0xE0 m_cameraDistanceClose
    f32 distanceFar_ = 0;                // +0xE4 m_cameraDistanceFar
    f32 moveSpeedX_ = 0;                 // +0xE8 m_cameraMoveSpeedX
    f32 moveSpeedY_ = 0;                 // +0xEC m_cameraMoveSpeedY
    f32 closeSpeedFactor_ = 0;           // +0xF0 m_cameraCloseSpeedFactor
    f32 zoomDuration_ = 0;               // +0xF4 m_cameraZoomDuration
    zd_MTH_tt_Curve* autoRecalCurve_ = nullptr;  // +0xF8 m_cameraAutoRecalCurve
    f32 autoRecalDuration_ = 0;          // +0x100 m_cameraAutoRecalDuration
    f32 zombiesZMax_ = 0, zombiesZMin_ = 0;      // +0x104, +0x108 m_Floor_Delta_Z_max / min_Zombies
    f32 fakeZMax_ = 0, fakeZMin_ = 0;            // +0x10C, +0x110 (_Fake_Zombies)
    f32 objectiveZMax_ = 0, objectiveZMin_ = 0;  // +0x114, +0x118 (_Objective)
    bool objectiveTvArrowOn_ = false;    // +0x11C m_Objective_TV_Arrow_Display_ON
    f32 objectiveTvArrowDist_ = 0;       // +0x120 m_Objective_TV_Arrow_Display_Dist
    f32 objectiveTvArrowZOffset_ = 0;    // +0x124 m_Objective_TV_Arrow_Display_Z_offset
    f32 otherZMax_ = 0, otherZMin_ = 0;  // +0x128, +0x12C (_Other)
    f32 objectiveCircleScale_ = 0;       // +0x130 m_UI_ObjectiveCircleScale
    f32 objectiveOtherFloorAlpha_ = 0;   // +0x134 m_UI_ObjectiveOtherFloorAlpha
    f32 dangerCircleScale_ = 0;          // +0x138 m_UI_DangerCircleScale
    i32 iconDisplayMode_ = 0;            // +0x13C m_IconDisplayMode
    zd_MTH_tt_Curve* newIconScaleCurve_ = nullptr;  // +0x140 m_crvNewIconScale
    f32 dotDisplayDuration_ = 0;         // +0x148 m_sonarDotDisplayDuration
    bool dotMatchCycle_ = false;         // +0x14C m_sonarDotDisplayDuration_MatchCycle
    f32 defaultRadius_ = 0;              // +0x150 m_defaultRadius
    f32 greenCircleFadingRatio_ = 0;     // +0x154 m_sonarGreenCircleDurationFadingRatio
    f32 aggressiveRadius_ = 0;           // +0x158 m_sonarSoundZombieAggressiveRadius
    bool sonarAuto_ = false;             // +0x15C m_sonarAutoReload (the level's: automatic)
    f32 sonarRadius_ = 0;                // +0x160 m_sonarRadius
    f32 sonarDuration_ = 0;              // +0x164 m_sonarDuration
    f32 sonarReload_ = 0;                // +0x168 m_sonarReloadDuration
    i32 level_ = 0;                      // +0x16C m_DRCUpgradeLevel (the game player's, levelRead)
    f32 manualRadius_ = 0, manualDuration_ = 0, manualReload_ = 0;  // +0x170..+0x178 m_ManualSonar*
    f32 autoRadius_ = 0, autoDuration_ = 0, autoReload_ = 0;        // +0x17C..+0x184 m_AutomaticSonar*
    f32 dbgSonarForceGreenCircleScale_ = 0;  // +0x198 m_DBG_SonarForceGreenCircleScale
    std::vector<AreaTextOasis> areaTextNameToOasis_;  // +0x1A0 m_AreaTextNameToOasis

    // Run time
    std::unique_ptr<zd_HudElement> black_;                  // +0x1B0 dps_blackMiniMap (player 7)
    bool blackShown_ = false;                               // +0x1B4
    std::array<std::unique_ptr<zd_HudElement>, 8> exits_;   // +0x1B8..+0x1D4: sortie1, its text, ...
    u32 exitCount_ = 0;                                     // +0x1D8
    zd_MDF* renderParams_ = nullptr;                        // +0x1DC: the worlds' MiniMap.rdp (0x28, ID 0x76)
    CAM_BaseCamera* savedCamera_ = nullptr;                 // +0x1E0 (a reference to its object in the DLL)
    u32 zone1_ = 0x80;                                      // +0x1E4: a touch zone (0x80 none)
    f32 greenAlpha_ = 1;                                    // +0x1E8: the sonar wave's alpha
    i32 sonarCycle_ = 0;                                    // +0x1EC
    u32 dotsInRadius_ = 0;                                  // +0x1F0
    u32 dotsShown_ = 0;                                     // +0x1F4: the dots on the map last time
    f32 zoomTime_ = 0;                                      // +0x1F8
    core::Vec3 lastPlayer_{}, lastSight_{};                 // +0x1FC, +0x208
    core::Vec3 cameraScroll_{};                             // +0x22C: the touch's scroll (x, y)
    core::Vec3 player2D_{}, player3D_{};                    // +0x238, +0x244
    bool newDot_ = false;                                   // +0x250
    zd_SoundKitPlayer soundKit_;                            // +0x2B0 (its own list +0x2BC)
    f32 sonarTime_ = 0;                                     // +0x2E4
    std::vector<Dot> dots_;                                 // +0x2EC
    u32 sonarSounds_ = 0;                                   // +0x2F8
    zd_OBJRef* closest_ = nullptr;                          // +0x2FC
    f32 closestDist2_ = 1e8f;                               // +0x300
    f32 soundTimer_ = 0;                                    // +0x308
    Rect trustRects_[4];                                    // +0x30C, +0x318, +0x324, +0x330
    Rect trustText_{};                                      // +0x33C
    f32 trustSize_ = 0;                                     // +0x348
    f32 trustTimer_ = 5;                                    // +0x34C
    void* trustTarget_ = nullptr;                           // +0x350
    u32 trustZones_[2] = {0x80, 0x80};                      // +0x358, +0x35C
    std::vector<std::unique_ptr<zd_HudElement>> markerIcons_;     // +0x364 (miniMap_%d)
    u32 markerIconsUsed_ = 0;                               // +0x370
    u32 field374_ = 0;                                      // +0x374: the doors counted (0x101E91D0; nothing reads it)
    u32 markersCount_ = 0;                                  // +0x378: the markers drawn as icons
    core::Vec3 cameraBanking_{};                            // +0x37C
    std::vector<std::unique_ptr<zd_HudElement>> objectiveIcons_;  // +0x38C (miniMapObj_%d)
    std::vector<bool> lostHiddenLogged_;  // tools only: the icons the lost items hide, to log the changes
    std::vector<std::unique_ptr<zd_HudElement>> arrowIcons_;      // +0x39C (miniMapObjArrow_%d)
    u32 arrowsUsed_ = 0;                                    // +0x3A8
    std::vector<std::unique_ptr<zd_HudElement>> dangerIcons_;     // +0x3B0 (miniMapDanger_%d)
    u32 zone2_ = 0x80;                                      // +0x3BC: a touch zone (0x80 none)
    f32 recalTime_ = 0;                                     // +0x3C0
    core::Vec3 recalFrom_{}, recalFromSight_{};             // +0x3C4, +0x3D0
    u32 floorIndex_ = 0x29A;                                // +0x3DC
    u32 hubFloorIndex_ = 0x29A;                             // +0x3E0
    i32 floorId_ = -1;                                      // +0x3E4
    std::array<i32, 6> floorObjectives_{};                  // +0x3E8..+0x3FC
    bool floorsDirty_ = false;                              // +0x400
    core::Vec3 touchPos_{};                                 // +0x404
    bool touched_ = false;                                  // +0x410
    zd_OBJRef* selected_ = nullptr;                         // +0x418
    core::Vec3 selectedPos_{};                              // +0x41C
    zd_OBJRef* popupObject_ = nullptr;                      // +0x428
    bool popupShown_ = false;                               // +0x430
    bool visible_ = false;                                  // +0x43C
    bool shown_ = false;                                    // +0xC4: shown (its on's zones and elements)
    f32 sonarUsedTime_ = 0;                                 // +0x440
    // +0x444: 1 close, 2 zooming, 4 on, 8 the camera placed, 0x10 / 0x20 the dots shown fell / rose,
    // 0x3C0 the save's floors' reveal (4 bits), 0x800 a sonar running, 0x10000 the camera's recal,
    // 0x20000 (the init clears it), 0x40000 the icons drawn (the minimap current or the inventory
    // shown), 0x80000 the minimap current, 0x100000 / 0x200000 / 0x400000 the trust question
    u32 state_ = 0;
};

}  // namespace rabbids
