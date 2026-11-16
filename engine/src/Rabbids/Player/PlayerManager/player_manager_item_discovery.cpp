// The Prepper's remark when an item is seen for the first time (docs/gameplay/flow/dialogues.md 8).
#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
constexpr i32 kTextFile = 0;       // the manager's own text modifier's file 0: PlayerItemDiscovery.txd
constexpr i32 kSubEntry = 0;       // the entry itself, not a variant
constexpr i32 kLinePriority = 1;   // above a line of priority 0, below the scripts' 3
}  // namespace

void PlayerManager::itemDiscoveryPlay(i32 item) {
    // 0x102DC330: the first row with that item type
    for (const ItemDiscoveryDialog& row : m_ItemDiscoveryDialogs) {
        if (row.itemType != item) continue;

        // 0x10298830(object, file, random, rank, sub-entry, priority)
        if (DialogManager* dialogs = DialogManager::instance())
            dialogs->ownerPlay(object, kTextFile, false, row.txdRank, kSubEntry, kLinePriority);
        return;
    }
}

}  // namespace rabbids
