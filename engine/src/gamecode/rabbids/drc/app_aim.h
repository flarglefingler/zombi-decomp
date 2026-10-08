#pragma once

#include <string>
#include <vector>

#include "abi/ai_model.h"
#include "reflx/reflection.h"

// rabbids::APPAim (hash 0x7462D5A0, size 0x560, registration 0x101DD630; a
// rabbids::DRCApplication): the GamePad's scanner and aim application, the DRC manager's
// application 18 (DRC_AppScanner.obj, DRC_AppScanner.reflx 2CD00C78). What's mirrored: its lists
// of the names the scanner gives (m_scannedEntities, m_scannedItems, m_matchupScannerInventory),
// which the HUD's loot log names its lines with (docs/gameplay/inventory.md 8). The scanner itself
// (its aim, its zoom, the scanning) isn't: the GamePad's (docs/deviations.md T71).
namespace rabbids {

class APPAim final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::APPAim";

    explicit APPAim(const reflx::View& values);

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

private:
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
