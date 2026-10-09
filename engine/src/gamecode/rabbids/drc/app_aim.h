#pragma once

#include <string>
#include <vector>
#include <memory>

#include "rabbids/drc/drc_application.h"
#include "reflx/reflection.h"

// rabbids::APPAim (hash 0x7462D5A0, size 0x560, registration 0x101DD630, vtable 0x1033A360):
// the GamePad's scanner (type 18) and sniper scope (type 7, DRC_AppSniper.obj). The scanner's
// inventory names and the sniper mode (m_currentType 1) use the same class. The scanner's own
// world scan is still outside this implementation (docs/deviations.md T71).
namespace rabbids {
class CAM_BaseCamera;
class zd_HudElement;

class APPAim final : public DRCApplication {
public:
    static constexpr const char* kClassName = "rabbids::APPAim";

    explicit APPAim(const reflx::View& values);

    // The APPAim vtable's overrides of the DRCApplication base (0x10339450): +0x10, +0x1C,
    // +0x68, +0x70, +0x80, +0x84, +0x8C, +0x90, +0x94 and +0x98. Other exposed slots retain
    // the base body. The mode-1 branches are 0x101DD3D0, 0x101DD0F0, 0x101D7F10, 0x101DB490,
    // 0x101D81C0, 0x101D82D0, 0x101D6CF0, 0x101D7460, 0x101D74B0 and 0x101D7F40.
    void zd_Reset() override;
    void zd_Update(f32 dt) override;
    std::string name() const override;
    void activeSet(bool on) override;
    bool ready() override;
    bool zd_Vt84() const override;
    void openingPhase(f32 dt) override;
    void shownPhase(f32 dt) override;
    void closingPhase(f32 dt) override;
    void shownStart(f32 dt) override;

    // 0x101DACA0: an item type's name: its m_scannedItems entry's rank in the menus' text bank
    // (0x101DB0E0(0, rank)); else, when asked, the scanner pickable type its
    // m_matchupScannerInventory entry pairs it with (0x101D56A0) and that one's name (0x101DB050);
    // else "UNKNOWN SCANNED ITEM !!!"
    std::string itemName(i32 type, bool matchup) const;
    // 0x101DB050 (without its own matchup): a scanner pickable type's name, its m_scannedEntities
    // entry's rank in the text bank; else "UNKNOWN SCANNED ENTITY !!!"
    std::string entityName(i32 type) const;
    // 0x101DB0E0: an entry of the menus' text bank (the players list's m_LocalizationMenuBank: file
    // `bank`, entry `rank`, sub-entry 0)
    static std::string text(i32 bank, i32 rank);

    // 0x10052220: a shown sniper application hides the weapon's ordinary HUD crosshair.
    bool hidesWeaponCrosshair() const { return currentType_ == 1 && (flags_ & 0x10u) != 0; }

private:
    void scopeViewUpdate();
    // 0x101D8090 (the activation's, the opening's and each shown frame's): the actor's views without
    // view 0 (vt+0xA0(its puppet's vt+0x154 & ~1, 0xF)); for the sniper, once (+0x1E0), with a
    // third-person puppet and a weapon in hand with one, both their depth ranges on (vt+0x14C(1, 1)).
    // [I] The controller's action set 1 (0x10196A90) isn't mirrored: the input pipeline (T81)
    void sightViews();
    void scopeZoomUpdate();
    void scopeEvent(bool shown);
    void scopeEnd();

    i32 currentType_ = 0;             // +0xD8: 1 sniper, 2 binocular, 3 scanner
    i32 zoomMin_ = 0, zoomMax_ = 0;  // +0x114 / +0x11C: powers of two
    f32 modelOffsetMin_ = 0, modelOffsetMax_ = 0;  // +0x118 / +0x120
    u32 ironSightKey_ = 0;           // +0x124: m_Model_IronSight
    zd_OBJ* ironSight_ = nullptr;    // the referenced kit object, 0x101D6100 / 0x101D74B0
    f32 zoom_ = 1;                   // +0x27C: the zoom, the camera's +0x34 (0x101D7A80)
    f32 openingZoom_ = 1;            // +0x2B8 (1 from the constructor 0x101D4900): the camera's +0x34 at the opening
    // The object's CAM_BaseCamera (DRC_AppSniper_Camera, 0x1001AE70), which the opening puts in its
    // game player's camera slot 1 with context 6 (0x101D6CF0) and the close takes out (0x101D74B0)
    CAM_BaseCamera* camera_ = nullptr;
    bool zoomAtMin_ = true;           // +0x55C bit 0; wheel actions 0x104 / 0x105
    bool scopeOpened_ = false;
    bool scopeShown_ = false;        // +0x26C / +0x26D
    bool thirdDepth_ = false;        // +0x1E0: the third-person puppet's depth range set (0x101D8090)
    std::unique_ptr<zd_HudElement> zoom2Hud_;  // +0x3DC: dps_sniper_x2 on FIRe player 4
    std::unique_ptr<zd_HudElement> zoom4Hud_;  // +0x3E8: dps_sniper_x4 on FIRe player 4
    struct Entry {
        i32 type = -1;  // +0: m_InventoryItemType / m_scannerPickableType
        i32 rank = -1;  // +4: m_oasisRank
    };
    struct Matchup {
        i32 scannerPickableType = -1;  // +0
        i32 inventoryItemType = -1;    // +4
    };
    std::vector<Entry> entities_;     // +0x198 m_scannedEntities
    std::vector<Entry> items_;        // +0x1A8 m_scannedItems
    std::vector<Matchup> matchups_;   // +0x1C8 m_matchupScannerInventory
};

}  // namespace rabbids
