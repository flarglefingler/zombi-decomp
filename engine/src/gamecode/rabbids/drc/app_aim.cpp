#include "rabbids/drc/app_aim.h"

#include "rabbids/player/player_manager.h"
#include "rabbids/string_struct.h"

namespace rabbids {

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

APPAim::APPAim(const reflx::View& values) {
    // 0x101DD630's lists (s_scannedEntity {m_scannerPickableType, m_oasisRank}, s_scannedItem
    // {m_InventoryItemType, m_oasisRank}, s_matchup_ScannerPickable_InventoryItem
    // {m_scannerPickableType, m_InventoryItemType}); the scanner's own fields aren't read
    for (auto [t, r] : pairs(values, "m_scannedEntities", "m_scannerPickableType", "m_oasisRank"))
        entities_.push_back({t, r});
    for (auto [t, r] : pairs(values, "m_scannedItems", "m_InventoryItemType", "m_oasisRank")) items_.push_back({t, r});
    for (auto [s, t] : pairs(values, "m_matchupScannerInventory", "m_scannerPickableType", "m_InventoryItemType"))
        matchups_.push_back({s, t});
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
    for (const Entry& e : items_)
        if (e.type == type) return text(0, e.rank);
    if (matchup) {
        // 0x101D56A0: the first matchup of the item type, its scanner pickable type's name (0x101DB050
        // without its own matchup)
        for (const Matchup& m : matchups_)
            if (m.inventoryItemType == type) return entityName(m.scannerPickableType);
    }
    return "UNKNOWN SCANNED ITEM !!!";
}

std::string APPAim::entityName(i32 type) const {
    // 0x101DB050 (its second argument 0)
    for (const Entry& e : entities_)
        if (e.type == type) return text(0, e.rank);
    return "UNKNOWN SCANNED ENTITY !!!";
}

}  // namespace rabbids
