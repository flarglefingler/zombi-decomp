#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"

#include <algorithm>

#include "Rabbids/Behaviours/Player/behaviour_weapon_clear.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

void AppInventory::setNaked(bool naked, OBJ* lootObject) {
    // 0x101F6480: a missing loot callback cancels the request without touching the inventory.
    naked_ = naked;
    if (!naked_) return;
    auto* loot = instanceOf<AI_InteractiveObjectCallback>(lootObject);
    if (!loot) {
        naked_ = false;
        return;
    }

    hotkeysReset();  // 0x101F3E20
    PlayableActor* actor = player_ ? player_->actor : nullptr;
    for (i32 index = 0; index < m_NbSlot + m_NbHolster; ++index) {
        Slot& slot = entry(index);
        const i32 type = slot.type;
        if (type == -1) continue;
        const i32 count = std::max(slot.count, 1);
        if ((type >= 0 && type < 0x56) || type == 0x12E || type == 0x12F) {
            if (actor) actor->weaponRemove(index);
        }

        const bool basic = type == 6 || type == 1 || type == 0x1F6 || type == 0x1F7;
        if (basic || loot->add(type, count)) slot = Slot{};  // 0x101F6450
    }

    // 0x101BFBD0 -> 0x10178310: save the recipient's contents even when m_Save is false.
    if (Universe* universe = Universe::instance()) {
        std::vector<SaveManager::LootItem> saved;
        for (i32 i = 0; i < loot->entryCount(); ++i) {
            const auto& item = loot->item(i);
            saved.push_back({item.type, item.count});
        }

        universe->saves().lootWrite(lootObject->saveKeyGet(), saved);
    }

    equipped_ = -1;
    if (actor) {
        BehaviourHandle handle;
        actor->startResumable(handle, std::make_unique<BehaviourWeaponClear>());
    }
}

}  // namespace rabbids
