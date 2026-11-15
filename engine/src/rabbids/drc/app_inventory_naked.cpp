#include "rabbids/drc/app_inventory.h"

#include <algorithm>

#include "rabbids/behaviours/player/behaviour_weapon_clear.h"
#include "rabbids/class_registration.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

void AppInventory::setNaked(bool naked, zd_OBJ* lootObject) {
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
    for (i32 index = 0; index < nbSlot_ + nbHolster_; ++index) {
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

        universe->saves().lootWrite(lootObject->zd_SaveKeyGet(), saved);
    }

    equipped_ = -1;
    if (actor) {
        zd_BehaviourHandle handle;
        actor->startResumable(handle, std::make_unique<zd_BehaviourWeaponClear>());
    }
}

}  // namespace rabbids
