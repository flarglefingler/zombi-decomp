#pragma once

#include <array>
#include <string>
#include <vector>
#include <memory>

#include "Abi/Input.h"
#include "Gear/Math/Math.h"
#include "Rabbids/UserInterface/GamePad/DRCApplication.h"
#include "Rabbids/Audio/SoundPlayers.h"
#include "Rabbids/Reflection/Reflection.h"

// APPAim.h: rabbids::APPAim, the GamePad's aim application. One class serves three uses, told apart by its
// mode (m_currentType): the sniper's scope, the binoculars and the scanner. Its parts are in this folder: the
// application's phases and the view (APPAim.cpp), the scanner's per-frame scan (AppAimScan.cpp), its levels,
// blue light and focus (AppAimScanner.cpp) and its HUD (AppAimScannerHud.cpp).
// Was: app_aim.h.
// Docs: docs/gameplay/scanner.md, docs/gameplay/firearms.md.
//
// rabbids::APPAim (hash 0x7462D5A0, size 0x560, registration 0x101DD630, vtable 0x1033A360):
// the GamePad's scanner (type 18, DRC_AppScanner.obj, m_currentType 3) and sniper scope (type 7,
// DRC_AppSniper.obj, m_currentType 1). The scanner's inventory names, its mode (Rabbids/UserInterface/GamePad/
// app_aim_scanner*.cpp: the view, the candidates, the focus, the scan and the analysis;
// docs/gameplay/scanner.md 3, 4) and the sniper's use the same class.
namespace Rabbids {
class CAM_BaseCamera;
class MiniMap;
class ScannerPickable;
class HudElement;

class APPAim final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPAim";

    // The mode (m_currentType, +0xD8): which of its three uses the object is
    static constexpr i32 kModeSniper = 1;     // DRC_AppSniper.obj, type 7
    static constexpr i32 kModeBinocular = 2;  // the binoculars
    static constexpr i32 kModeScanner = 3;    // DRC_AppScanner.obj, type 18

    explicit APPAim(const reflx::View& values);
    ~APPAim() override;

    // The APPAim vtable's overrides of the DRCApplication base (0x10339450): +0x10, +0x1C,
    // +0x68, +0x70, +0x80, +0x84, +0x8C, +0x90, +0x94 and +0x98. Other exposed slots retain
    // the base body. The mode-1 branches are 0x101DD3D0, 0x101DD0F0, 0x101D7F10, 0x101DB490,
    // 0x101D81C0, 0x101D82D0, 0x101D6CF0, 0x101D7460, 0x101D74B0 and 0x101D7F40.
    void reset() override;
    void update(f32 dt) override;
    std::string name() const override;
    void activeSet(bool on) override;
    bool ready() override;
    bool vt84() const override;
    void openingPhase(f32 dt) override;
    void shownPhase(f32 dt) override;
    void closingPhase(f32 dt) override;
    void shownStart(f32 dt) override;

    // 0x101DACA0: an item type's name: its m_scannedItems entry's rank in the menus' text bank
    // (0x101DB0E0(0, rank)); else, when asked, the scanner pickable type its
    // m_matchupScannerInventory entry pairs it with (0x101D56A0) and that one's name (0x101DB050);
    // else "UNKNOWN SCANNED ITEM !!!"
    std::string itemName(i32 type, bool matchup) const;

    // 0x101DB050: a scanner pickable type's name, its m_scannedEntities entry's rank in the text bank;
    // else, when asked, the item its m_matchupScannerInventory entry pairs it with (0x101D5E80) and
    // that one's name (0x101DACA0 without its matchup); else "UNKNOWN SCANNED ENTITY !!!"
    std::string entityName(i32 type, bool matchup = false) const;

    // 0x101D56F0: an inventory item's line icon on the scanner's HUD
    static i32 itemIcon(i32 item);

    // 0x101DB0E0: an entry of the menus' text bank (the players list's m_LocalizationMenuBank: file
    // `bank`, entry `rank`, sub-entry 0)
    static std::string text(i32 bank, i32 rank);

    // 0x10052220: a shown sniper application hides the weapon's ordinary HUD crosshair.
    bool hidesWeaponCrosshair() const { return currentType_ == kModeSniper && shown(); }

    // 0x10052220: the application's shown phase (+0xD0 bit 4), which the weapon's aim ray waits out
    bool shownPhase() const { return shown(); }

    // 0x101D7F00: the view's matrix (+0x1EC, 0x101D6100's), which a shot takes its aim from while the
    // sniper is the GamePad's current application (the actor's 0x100E5BC0)
    const Gear::Mat4& viewMatrix() const { return view_; }

    // The weapon's shot (0x10055620, a Remington, m_WeaponType 0x12 with m_DRC_HaveAimApplication):
    // the kick started while the sniper is shown (+0xD0 bit 4, mode 1): +0x1DA
    void recoilStart() {
        if (currentType_ == kModeSniper && shown()) recoilOn_ = true;
    }

    // --- The scanner (mode 3; rabbids/drc/app_aim_scanner*.cpp; docs/gameplay/scanner.md 3, 4) ---
    // 0x101DCFF0: the game player 0's Prepper pad level (0x102DBCF0(0), 0x1019A070) into
    // m_DRCUpgradeLevel (+0x174) and what it allows: above 1 the scanner (+0x17C), the CCTV's
    // detection and analysis, the blockers', the pickups' detection, the messages' and zombies'
    // detection; above 2 the pickups' and zombies' analysis; above 3 the messages'; above 4 the door
    // hacking device; the range class (+0x39C: 0 up to 1, 1 at 2, 2 at 3 and 4, 3 above) and its range
    // (+0x178: none, m_ScannerRangeShort, Medium, High)
    void levelsUpdate();
    bool scannerEnabled() const { return m_ScannerEnabled; }  // +0x17C m_ScannerEnabled

    // +0x140 m_scannerObject: the pad's model in the survivor's hand while scanning (GPE_DRC.obj, the
    // kit's object; behaviour 0x47 links it, 0x10102830), null without one
    OBJ* scannerObject() const;

#ifdef ZD_VR
    // The scanner in the player's own hand (AppAimHand.cpp): out, and put where the hand is, once a frame. `aim` is where
    // the hand points, `grip` its fist
    bool shown() const;  // it may be shown in the hand
    bool held() const;   // it is up, and its screen with it
    void heldSet(bool on) { held_ = on; }  // the behaviour's, once the weapon is down
    void hold(const Gear::Mat4& aim, Gear::Vec3 grip);
    static f32 handSpan();  // between the two edges' fists

    // The pad alone, not scanning: its middle for a left hand on its left edge, its model put there (`pad` has the axes of
    // who looks at its screen: right, ahead, up), and its screen
    static Gear::Vec3 padMiddle(const Gear::Mat4& pad, Gear::Vec3 leftGrip);
    void padPlace(const Gear::Mat4& pad);
    static constexpr f32 kPadMargin = io::kPadMargin;
    static io::HandScreen padScreen(const Gear::Mat4& pad);
#endif

    // 0x101DB2D0: the door hacking device (+0x196) on a code lock (types 0x12, 0x16) or its scan (+0x3D0)
    bool doorHackingDevice(const ScannerPickable* pickable) const;

    // 0x101D8200: the levels asked again (0x101DCFF0), then the door hacking device (+0x196)
    // +0x1D8 m_Display_CCTV_Camera_Arrow: a CCTV camera's analysis marks it pointing at its hub (0x101DFB80)
    bool displayCctvArrow() const { return m_Display_CCTV_Camera_Arrow; }
    bool hackingDevice() {
        levelsUpdate();
        return m_DoorHackingDevice;
    }

    // 0x101DA430: a blocker's type (a door's lock: 0xE, 0x10, 0x12, 0x14, 0x16, 0x18, 0x1A, 0x35..0x37,
    // 0x52, 0x53)
    static bool blockerType(i32 type);

    // 0x101DA4B0: a container's type (the loot callbacks': 5..9, 0x1B..0x1D, 0x21, 0x39, 0x55)
    static bool containerType(i32 type);

    // 0x101DA530: an item's type (the pickups')
    static bool itemType(i32 type);

    // +0x178 m_scannerDistanceDetection: how far the TV's markers of scanned things show (0x101DF630)
    f32 distanceDetection() const { return m_scannerDistanceDetection; }

private:
    // A pickable the scanner keeps (8 bytes: the object's reference, OBJ_ObjRefGet, and the instance)
    struct Target {
        OBJRef* ref = nullptr;
        ScannerPickable* pickable = nullptr;
        OBJ* object() const;  // SCR_ObjRefResolve, null once it's gone
        void clear() { *this = {}; }
    };

    // 0x101DB490's mode-3 parts (on: the ambient sound, the scanner shown, the focus cleared;
    // off: the sounds stopped, the scanner hidden)
    void scannerActiveSet(bool on);

    // 0x101D8640 / 0x101D88C0: the scanner's look on or off (the worlds' modifiers 0xCB / 0xCC of
    // class 0x28, the blue light and its flares, the torch) and the DRC manager's +0x6E0 0x400000 /
    // 0x800000
    void scannerLook(bool on);

    // 0x101D8520: the blue light (m_BlueLight_Object) at the pad's model's position 3 cm along its Z
    // (vt+0x34), turned as the scanner's view (this object's matrix with that translation,
    // MTH_M44TranslationGet / Set, OBJ_MatrixSetM44)
    void blueLightPlace();

    // The blue light's object (+0x168) and its flares on the pad (+0x290 VFX_BlueLight_Third.obj
    // 5800B3D0, +0x298 VFX_BlueLight_Third_Flare.obj 5800B3D6; the kit's objects), null without them
    OBJ* blueLight() const;
    static OBJ* blueFlare(u32 key);
    static constexpr u32 kBlueFlare = 0x5800B3D0;
    static constexpr u32 kBlueFlare2 = 0x5800B3D6;

    // 0x101D6CF0's mode-3 part: the candidates and the focus cleared, the zoom m_ScannerFocal; the
    // view's base (viewOpen); the camera in the game player's slot 1; the pickups' scanner highlight
    // on (0x10169C50)
    void scannerOpening();

    // The point of view the scan is made from: view 0, which the scanner's camera has while it is up; with the scanner in
    // the player's own hand (ZD_VR), its own
    Gear::Vec3 scanEye() const;
    Gear::Vec3 scanPoint(const Gear::Vec3& position) const;  // as CAM_View3Dto2D
    bool inHand() const;
#ifdef ZD_VR
    f32 handFocal() const;
    bool held_ = false;
#endif

    // --- The view (Rabbids/UserInterface/GamePad/AppAim/APPAim.cpp), the sniper's and the scanner's ---
    // 0x101D6CF0's common part, once an activation: the view's base (the player camera's matrix,
    // levelled), its yaw 0 and its pitch the actor's puppet's, its offset from the player's position
    void viewOpen();

    // 0x101D6100, each shown frame: the controller's look by the mode's m_Pad_CoefRotationFromAimView
    // turns the base at the player's position (the yaw within m_MaxHorizontalAngle, the scanner's
    // unlimited; the pitch within m_MaxVerticalAngle); the scanner's at the actor's head, the
    // sniper's iron sight along its sight
    void viewUpdate(f32 dt);

    // 0x101DCDE0 (in 0x101D6100, after the turn): the shot's kick, while started (+0x1DA) and within
    // m_AimSniper_RecoilShoot (+0x12C): the curve's value at its time (+0x1DC; halved at the second
    // zoom) lifts the view's sight toward up (DAT_1035C0E8), its Y and Z turned about X by that angle;
    // past the curve the kick over (the time 0)
    void recoilKick(f32 dt, Gear::Mat4& matrix);
    static void viewTurnYaw(Gear::Mat4& matrix, f32 angle);
    static void viewTurnPitch(Gear::Mat4& matrix, f32 angle);

    // 0x101D74B0's mode-3 part: the HUD's scanner hidden, the pickups' highlight off, the focus
    // released, the scanned non-persistent pickables retired (+0xC3)
    void scannerClosing();

    // 0x101DBA40 (Rabbids/UserInterface/GamePad/AppAim/AppAimScan.cpp): once a frame, the candidates (the game manager's
    // list within reach), their tests and the focus (0x101D8B20), the scan, its progress, its
    // analysis and result, the HUD and the sounds
    void scanUpdate(f32 dt);

    // 0x101D8B20 (Rabbids/UserInterface/GamePad/AppAim/AppAimScan.cpp): a candidate's test: rendered (or its custom
    // bit 2), in range, on screen, in sight (a ray through the look-through materials); its tag on the
    // HUD; within the validation circle the nearest to the centre focused (0x101DB380)
    bool targetTest(f32 dt, const Target& candidate, const Gear::Vec3& camera, const Gear::Vec3& player, u32* inCircle);

    // 0x101DB380: the focus (+0x370 / +0x374) set, the previous one released (0x101E0890)
    void focusSet(const Target& target);

    // 0x101DB310(0) / 0x101DB380's release: the info lines cleared (0x101DB180(4)), the focused one
    // released (0x101E0890), the focus and the loot's state cleared
    void focusClear();

    // 0x101DAFF0: a pickable's scan time: the door hacking device's m_DoorHacking_Duration, else 1
    // with an m_ScanDuration of 0 or more ([I] the DLL's: 1, not the duration), else
    // m_targetScanDurationDefault
    f32 scanDuration(const ScannerPickable* pickable) const;

    // 0x101D8A10: whether the pickable's type is analysed at this level (0x101DCFF0's flags)
    bool analysable(i32 type);

    // 0x101D82E0: nothing left to scan (a minimap objective; known and analysed, or known and not
    // analysable)
    bool scanOver(const ScannerPickable* pickable);

    // 0x101D9960 (Rabbids/UserInterface/GamePad/AppAim/AppAimScannerHud.cpp): the HUD's scanner (the GamePad part's
    // displayScannerEvent, 0x1012A650): shown, the progress, the target's name, lines and icon, and the
    // caller's last argument. (Its fourth, the target's count, isn't read)
    void display(bool shown, i32 progress, const Target* target, i32 last);

    // 0x101DB180: the scanner's info lines from `count` back hidden (displayLootEvent(0, i, "", 1, 0))
    void linesClear(i32 count);

    // 0x101DA140: the first info line (displayLootEvent(1, 0, text, icon, flag)), the others hidden
    void lineShow(const std::string& text, i32 icon, bool flag);

    // 0x101DB200: the texts loaded once (+0x3F0: the menus' bank's file 1, entries 0..46), then the
    // HUD's scannerInitEvent (+0x4AC: 0, 1, 2)
    void textsLoad();

    // 0x101D83E0(page, force): the HUD's blue light button page (+0x3C4): unless it is the page already
    // shown (and not `force`), with the game player (+0x98) and the HUD's GamePad part: the texts loaded
    // (0x101DB200), then setScannerLightEvent for the page (0 hidden, 1 and 2 shown at state 2 and 3).
    // Only the activation's (0, 1) is ever asked
    void scannerLightPage(i32 page, bool force);

    // 0x101DAB00 -> 0x101D5F30: the HUD's icon of a target (its type and variant)
    i32 iconOf(const Target& target, i32 count);

    // 0x101DA670 (Rabbids/UserInterface/GamePad/AppAim/AppAimScannerHud.cpp): a target's name, details, contents' count and
    // line icon (a zombie's and a container's contents: their `index`th entry, −1 the first five)
    void targetInfo(const Target& target, std::string* name, std::string* details, i32* count, i32 index,
                    i32* lineIcon);

    // 0x101DA1B0: a known zombie's or container's contents on the info lines
    void contentsShow(const Target& target, i32 count);

    // 0x101D5E80: the inventory item a scanner type's matchup names; 0x101DA610: a blocker's
    // m_scannedBlockers entry (its unblocker and help text's rank)
    bool matchupItem(i32 type, i32* item) const;
    bool blockerHelp(i32 type, i32* unblocker, i32* helpRank) const;

    // 0x101DAD30: a message's code line (DAT_1037FD68, kept between calls)
    std::string messageCode(const ScannerPickable& pickable);
    std::string messageCode_;

    i32 currentType_ = 0;  // +0xD8: 1 sniper, 2 binocular, 3 scanner

    // 0x101D8090 (the activation's, the opening's and each shown frame's; the sniper's, and the
    // scanner's while its time on is 0, +0x3A0): the actor's views without view 0 (vt+0xA0(its
    // puppet's vt+0x154 & ~1, 0xF)); for the sniper, once (+0x1E0), with a third-person puppet and a
    // weapon in hand with one, both their depth ranges on (vt+0x14C(1, 1)).
    // [I] The controller's action set 1 (0x10196A90) isn't mirrored: the input pipeline (T81)
    void sightViews();
    void scopeZoomUpdate();
    void scopeEvent(bool shown);
    void scopeEnd();

    i32 zoomMin_ = 0;  // +0x114: a power of two
    i32 zoomMax_ = 0;  // +0x11C: a power of two
    f32 modelOffsetMin_ = 0;  // +0x118
    f32 modelOffsetMax_ = 0;  // +0x120
    u32 m_Model_IronSight = 0;  // +0x124: m_Model_IronSight
    OBJ* ironSight_ = nullptr;  // the referenced kit object, 0x101D6100 / 0x101D74B0
    f32 zoom_ = 1;  // +0x27C: the zoom, the camera's +0x34 (0x101D7A80)
    f32 openingZoom_ = 1;  // +0x2B8 (1 from the constructor 0x101D4900): the camera's +0x34 at the opening

    // The object's CAM_BaseCamera (DRC_AppSniper_Camera, 0x1001AE70), which the opening puts in its
    // game player's camera slot 1 with context 6 (0x101D6CF0) and the close takes out (0x101D74B0)
    CAM_BaseCamera* camera_ = nullptr;
    bool zoomAtMin_ = true;  // +0x55C bit 0; wheel actions 0x104 / 0x105
    bool scopeOpened_ = false;
    bool scopeShown_ = false;  // +0x26C / +0x26D
    bool thirdDepth_ = false;  // +0x1E0: the third-person puppet's depth range set (0x101D8090)
    std::unique_ptr<HudElement> zoom2Hud_;  // +0x3DC: dps_sniper_x2 on FIRe player 4
    std::unique_ptr<HudElement> zoom4Hud_;  // +0x3E8: dps_sniper_x4 on FIRe player 4
    struct Entry {
        i32 type = -1;  // +0: m_InventoryItemType / m_scannerPickableType
        i32 rank = -1;  // +4: m_oasisRank
    };

    struct Matchup {
        i32 scannerPickableType = -1;  // +0
        i32 inventoryItemType = -1;  // +4
    };

    std::vector<Entry> m_scannedEntities;  // +0x198 m_scannedEntities
    std::vector<Entry> m_scannedItems;  // +0x1A8 m_scannedItems
    std::vector<Matchup> m_matchupScannerInventory;  // +0x1C8 m_matchupScannerInventory
    struct Blocker {
        i32 type = -1;  // m_blockerType
        i32 unblocker = -1;  // m_unblockerType
        i32 helpRank = -1;  // m_helpOasisRank
    };

    std::vector<Blocker> m_scannedBlockers;  // +0x1B8 m_scannedBlockers

    // The scanner's reflected fields (0x101DD630)
    f32 m_ScannerFocal = 1;  // +0xEC m_ScannerFocal
    f32 m_scannerDistanceHysteresis = 0;  // +0x148 m_scannerDistanceHysteresis
    f32 m_targetValidationDistanceMin2D = 0;  // +0x14C m_targetValidationDistanceMin2D
    f32 m_targetValidationDistanceMin2DHysteresis = 0;  // +0x150 m_targetValidationDistanceMin2DHysteresis
    f32 m_targetScanDurationDefault = 0;  // +0x154 m_targetScanDurationDefault
    f32 m_targetScanDecreaseDuration = 1;  // +0x158 m_targetScanDecreaseDuration
    f32 m_DoorHacking_Duration = 0;  // +0x164 m_DoorHacking_Duration
    u32 m_BlueLight_Object = 0;  // +0x168 m_BlueLight_Object
    u32 m_scannerObject = 0;  // +0x140 m_scannerObject
    i32 m_DRCUpgradeLevel = 0;  // +0x174 m_DRCUpgradeLevel
    f32 m_scannerDistanceDetection = 0;  // +0x178 m_scannerDistanceDetection
    bool m_ScannerEnabled = false;  // +0x17C m_ScannerEnabled
    f32 m_ScannerRange = 0;  // +0x180 m_ScannerRangeShort (+0x39C range class 0)
    f32 rangeMedium_ = 0;  // +0x184 m_ScannerRangeMedium
    f32 rangeHigh_ = 0;  // +0x188 m_ScannerRangeHigh
    bool m_detectCCTV = false;  // +0x18C m_detectCCTV
    bool m_analyseCCTV = false;  // +0x18D m_analyseCCTV
    bool m_detectBlockers = false;  // +0x18E m_detectBlockers
    bool m_analyseBlockers = false;  // +0x18F m_analyseBlockers
    bool m_detectPickUpAndContainers = false;  // +0x190 m_detectPickUpAndContainers
    bool m_analysePickUpAndContainers = false;  // +0x191 m_analysePickUpAndContainers
    bool m_detectMessages = false;  // +0x192 m_detectMessages
    bool m_analyseMessages = false;  // +0x193 m_analyseMessages
    bool m_detectZombies = false;  // +0x194 m_detectZombies
    bool m_analyseZombies = false;  // +0x195 m_analyseZombies
    bool m_DoorHackingDevice = false;  // +0x196 m_DoorHackingDevice
    bool m_Display_CCTV_Camera_Arrow = false;  // +0x1D8 m_Display_CCTV_Camera_Arrow

    // The scanner's run time
    std::vector<Target> candidates_;  // +0x31C (+0x320 count)
    Target scanning_;  // +0x328: being scanned
    Target decreasing_;  // +0x330: dropped while scanned, its progress going down
    f32 progress_ = 0;  // +0x338: the scan's time
    f32 progressDuration_ = 0;  // +0x288: the scan's duration
    std::array<bool, 4> linesShown_{};  // +0x340..+0x343
    bool scanningSound_ = false;  // +0x344
    bool decreasingShown_ = false;  // +0x345
    Target focus_;  // +0x370 / +0x374: the focused pickable
    Target previousFocus_;  // +0x378: last frame's
    bool focusOver_ = false;  // +0x380: the focused one's reveal over
    f32 revealTime_ = 0;  // +0x384: its reveal's time (0x101D8360)
    f32 bestDistance_ = 0;  // +0x388: the focus's distance², 1e6 when none
    f32 bestScreen_ = 0;  // +0x38C: the focus's distance from the screen's centre, 99.9 when none
    u32 focusTested_ = 0;  // +0x390: the focus passed its test this frame
    u32 rays_ = 0;  // +0x394: the sight rays cast this frame
    bool analysing_ = false;  // +0x398: the focus's type analysed at this level
    i32 levelClass_ = 0;  // +0x39C
    f32 scanTime_ = 0;  // +0x3A0: the time on
    bool scannerShown_ = false;  // +0x3B9 (0x101D8640 on, 0x101D88C0 off)

    // +0x2A0: the minimap's application (the DRC manager's 0x102AABF0(0xB)), cached by the scan's update
    // (LAB_101DCBCC) once there is one; its floor test (0x101EBAA0) gives the tags and icons of the
    // minimap's objectives off the player's floor (0x101D5BD0: 0x16, 0x101D5F30: 0x1B)
    MiniMap* minimap_ = nullptr;

    // The view (0x101D6CF0, 0x101D6100)
    f32 m_Pad_CoefRotationFromAimView_Scanner = 0;  // +0xE0 m_Pad_CoefRotationFromAimView_Scanner
    f32 m_Pad_CoefRotationFromAimView_SniperInZoom2 = 0;  // +0xE4 m_Pad_CoefRotationFromAimView_SniperInZoom2
    f32 m_Pad_CoefRotationFromAimView_SniperInZoom4 = 0;  // +0xE8 m_Pad_CoefRotationFromAimView_SniperInZoom4
    f32 m_MaxVerticalAngle = 0;  // +0x134 m_MaxVerticalAngle (degrees)
    f32 m_MaxHorizontalAngle = 0;  // +0x138 m_MaxHorizontalAngle (degrees)
    Gear::Mat4 viewBase_;  // +0x2BC: the view's base, the player camera's at the opening
    Gear::Vec3 viewOffset_;  // +0x2FC: the base's position from the player's at the opening
    Gear::Mat4 view_;  // +0x1EC: the view's matrix (0x101D6100)
    MathCurve* m_AimSniper_RecoilShoot = nullptr;  // +0x12C m_AimSniper_RecoilShoot
    bool recoilOn_ = false;  // +0x1DA: the shot's kick running
    f32 recoilTime_ = 0;  // +0x1DC: its time
    f32 viewPitch_ = 0;  // +0x2B0: the view's pitch
    f32 viewYaw_ = 0;  // +0x2B4: the view's yaw
    bool torchWasOn_ = false;  // +0x3C1: the torch before the scanner (+0x950)
    i32 lootState_ = 0;  // +0x3CC: the loot's sequence (type 0xB)
    bool deviceScan_ = false;  // +0x3D0: the door hacking device's scan
    std::vector<std::string> texts_;  // +0x3F0: 47 texts (+0x4AC loaded)
    i32 lightPage_ = -1;  // +0x3C4: the blue light button's page (-1 after the reset, 0x101DD3D0)
    bool scannerInitSent_ = false;  // +0x4AC's 2
    std::vector<std::unique_ptr<HudElement>> tags_;  // +0x34C: scanTag_%d on player 4
    u32 tagsUsed_ = 0;  // +0x358
    u32 inCircle_ = 0;  // +0x550
    f32 stillTime_ = 0;  // +0x554
    u32 lastUpdate_ = kNoUpdate;  // +0x558: the AI manager's update count of the last scan
    bool ambientPlaying_ = false;  // +0x55C bit 8
    bool scanPlaying_ = false;  // +0x55C bit 0x10

    // The AI manager's update count before the first scan (nothing scanned yet)
    static constexpr u32 kNoUpdate = 0xFFFFFFFFu;

    // +0x4D0: the object's sound helper, with its lists +0x514 (the scan's sounds), +0x528 (the
    // ambient, item 1) and +0x53C (the scan's loop, item 10)
    SoundKitPlayer sounds_;
    SoundInstanceList oneShots_;
    SoundInstanceList ambient_;
    SoundInstanceList scanLoop_;
};

}  // namespace Rabbids
