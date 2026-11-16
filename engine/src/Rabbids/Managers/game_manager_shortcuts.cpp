// rabbids::GameManager's shortcuts: m_ShortcutMap's items, the sewer manholes the macro map travels
// between, which a manhole's unlock discovers and the scripts lock (docs/gameplay/flow/macro_map.md 5).
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/score_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

// 0x102AAE70 on the AI manager's DRC manager (+0x5C): its application 24 (+0x2F4)
APPMacroMap* macroMap() {
    DRCManager* drc = DRCManager::instance();
    return drc ? drc->macroMap() : nullptr;
}

// 0x101C01B0: with the game manager, the save manager's shortcuts (+0xD50) from its items (0x101B34A0)
void recordToSave(const GameManager& gm) {
    if (Universe* u = Universe::instance()) u->saves().shortcutsSet(gm.shortcutsRecord());
}

}  // namespace

void GameManager::shortcutsRead(const reflx::View& values) {
    // m_ShortcutMap (+0x3E8): rabbids::ShortcutMap {m_ShortcutList}, each a rabbids::ShortcutItem
    // {m_Name +0, m_ShortcutId +4, m_TargetMapId +0xC, m_Discovered +0x14, m_TargetMapByMission +0x18}
    const reflx::View map = values.structField("m_ShortcutMap");
    for (size_t i = 0, n = map.arraySize("m_ShortcutList"); i < n; i++) {
        const reflx::View e = map.element("m_ShortcutList", i);
        ShortcutItem item;
        item.name = e.stringField("m_Name").value_or("");
        item.shortcutId = enumValue(e, "m_ShortcutId");
        item.targetMapId = enumValue(e, "m_TargetMapId");
        item.discovered = e.boolField("m_Discovered").value_or(false);
        item.targetMap = KeyByMission(e.structField("m_TargetMapByMission"));
        m_ShortcutMap.push_back(std::move(item));
    }
}

bool GameManager::shortcutDiscovered(i32 mapId) const {
    // 0x101B3520: none for map 0
    if (mapId == 0) return false;
    const ShortcutItem* item = shortcutOfMap(mapId);
    return item && item->discovered;
}

const GameManager::ShortcutItem* GameManager::shortcutOfMap(i32 mapId) const {
    // 0x101B32E0
    if (mapId == 0) return nullptr;
    for (const ShortcutItem& item : m_ShortcutMap)
        if (item.targetMapId == mapId) return &item;

    return nullptr;
}

void GameManager::shortcutDiscover(i32 shortcutId) {
    // 0x101B38D0
    if (shortcutId == 0) return;
    ShortcutItem* item = nullptr;
    for (ShortcutItem& i : m_ShortcutMap)
        if (i.shortcutId == shortcutId) {
            item = &i;
            break;
        }
    if (!item || item->discovered) return;
    if (APPMacroMap* map = macroMap()) map->sewersSet(item->targetMapId, true);  // 0x102159D0
    item->discovered = true;
    recordToSave(*this);

    // Each active player (0x102DBCF0 over the four slots, set) gets the score's event 3
    // (0x10024280, 0x102A80E0)
    if (ScoreManager* score = ScoreManager::instance())
        for (i32 i = 0; i < 4; i++)
            if (const PlayerManager* pm = PlayerManager::instance(); pm && pm->player(u32(i)))
                score->award(i, ScoreManager::kManhole);
    shortcutsCount();
}

void GameManager::shortcutLock(i32 shortcutId) {
    // 0x101B3370
    if (shortcutId == 0) return;
    ShortcutItem* item = nullptr;
    for (ShortcutItem& i : m_ShortcutMap)
        if (i.shortcutId == shortcutId) {
            item = &i;
            break;
        }
    if (!item) return;
    if (APPMacroMap* map = macroMap()) map->sewersSet(item->targetMapId, false);  // 0x102159D0
    if (item->discovered) {
        item->discovered = false;
        recordToSave(*this);
    }

    shortcutsCount();
}

void GameManager::shortcutsRestore(const std::vector<i32>& ids) {
    // 0x101B3430
    if (ids.empty()) return;
    for (ShortcutItem& item : m_ShortcutMap) {
        bool in = false;
        for (i32 id : ids) in = in || id == item.shortcutId;
        item.discovered = in;
    }
}

std::vector<i32> GameManager::shortcutsRecord() const {
    // 0x101B34A0
    std::vector<i32> ids;
    for (const ShortcutItem& item : m_ShortcutMap)
        if (item.discovered) ids.push_back(item.shortcutId);

    return ids;
}

void GameManager::shortcutsCount() {
    // The items counted until two discovered (+0x3F8; 0x101B3320 after its restore)
    i32 n = 0;
    for (const ShortcutItem& item : m_ShortcutMap) {
        if (2 <= n) break;
        n += item.discovered ? 1 : 0;
    }

    twoDiscovered_ = 1 < n;
}

}  // namespace rabbids
