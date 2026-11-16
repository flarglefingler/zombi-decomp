// rabbids::AppInventory's load (0x101F9610): the save's inventory layout into the slots, the
// torch's state from its item, the current item taken out (docs/gameplay/inventory.md 3.2). The game
// flags' bit 6 (the versus modes) is taken as 0, the campaign's (docs/deviations.md T18).
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"

#include "Rabbids/Behaviours/Player/behaviour_weapon_switch.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
bool weapon(i32 t) { return (-1 < t && t < 0x56) || t == 0x12E || t == 0x12F; }

// Behaviour 0x25 (mode 2, `type`) started resumably on the player, unless its puppet's signal list
// 0x177C is live (0x100D8920 or the table's 0x1025D300, 0x10253DA0); false when not started
bool takeOut(PlayableActor* a, i32 type) {
    if (!a || !a->puppet() || a->puppet()->signalNow(0x177C)) return false;
    BehaviourHandle h;
    a->startResumable(h, std::make_unique<BehaviourWeaponSwitch>(2, type));
    return true;
}
}  // namespace

void AppInventory::load(const InventoryLayout& layout) {
    // 0x101F9610. (+0x98, +0xA0, +0x90C: the game player, its pad and the Inventory, set once: the
    // Inventory's here, Inventory::playerSet)
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = manager ? manager->actor() : nullptr;
    slotsLoad(layout);

    // The current item: currentItem when it's a weapon slot, else the first weapon slot (0x101F6910)
    i32 current = layout.currentItem;
    if (current < 0 || !weapon(slots_[size_t(current)].type)) current = firstWeaponSlot();
    if (u32(current) < u32(kSlots)) {
        takeOut(actor, slots_[size_t(current)].type);
    } else {
        // (none, or a holster's): the first weapon slot's (0..0x56), once
        for (i32 i = 0; i < kSlots; i++) {
            const i32 t = slots_[size_t(i)].type;
            if (-1 < t && t < 0x57) {
                takeOut(actor, t);
                break;
            }
        }
    }

    emptyCount();  // 0x101F91E0
}

void AppInventory::slotsLoad(const InventoryLayout& layout) {
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = manager ? manager->actor() : nullptr;
    if (layout.items.empty()) {
        // 0x101F7BF0: the Inventory's instances' counts back into the slots. [I] Not mirrored: a
        // level's start has none (the Inventory is new)
    } else {
        m_NbSlot = layout.nbSlot < kSlots ? layout.nbSlot : kSlots;  // MTH_IntMin(nb_slot, 30)
        for (i32 k = 0; k < 4; k++) {
            const i32 h = i32(layout.hotkeys >> (5 * k)) & 0x1F;
            hotkeys_[k] = h == 0x1F ? -1 : h;
        }

        for (size_t i = 0; i < layout.items.size() && i < size_t(kSlots); i++) slotLoad(i32(i), layout.items[i], actor);
    }
}

void AppInventory::slotLoad(i32 i, const InventoryLayout::Item& item, PlayableActor* actor) {
    // 0x101F9610's loop, slot i
    Slot& s = slots_[size_t(i)];
    s.type = item.type;
    if (item.type == 0x1F7 || item.type == 0x1F6) {
        // The torch: countMax 99, the count at most 99; the actor's torch on (503) or off (502,
        // 0x100E2470 without the drain), its battery the count; (the GamePad's battery item,
        // 0x100E2650: the screen's)
        s.countMax = 99;
        s.count = item.count < 99 ? item.count : 99;
        if (actor) actor->flashLightLoad(item.type == 0x1F7, f32(s.count));
    } else {
        // The type's template's PickableObject (0x1024A530, 0x100D9000): without one, the count
        // at most the slot's countMax; with one, a weapon (0..0x55, 0x12E, 0x12F) takes its
        // template's item instance's clip capacity (0x10169600, 0x100D9140, WE+0x4B0) when it
        // has one, anything else the pickup's m_Pickable_CapacityMax
        s.count = item.count;
        const i32 t = s.type;
        i32 max = 0, capacity = -1;
        bool hasWeapon = false;

        if (!inventory_ || !inventory_->templatePickable(t, nullptr, &max, &hasWeapon, &capacity)) {
            s.count = s.count < s.countMax ? s.count : s.countMax;
        } else if (!weapon(t)) {
            if (u32(t - 100) < 0xB || s.countMax < 1 || max < s.countMax) s.countMax = max;
            if (s.count < 0 || s.countMax < s.count) s.count = max;
        } else if (hasWeapon) {
            s.countMax = capacity;
            if (s.count < 0 || capacity < s.count) s.count = capacity;
        }
    }

    if (inventory_) inventory_->itemInstance(s.type, false);  // 0x10249EC0(type, 0)
}

bool AppInventory::slotPut(i32 type, i32 count) {
    // Tools only (docs/deviations.md 7): the first free slot in use loaded with {type, count} as the
    // load loads a slot
    PlayerManager* manager = PlayerManager::instance();
    PlayableActor* actor = manager ? manager->actor() : nullptr;
    for (i32 i = 0; i < m_NbSlot; i++) {
        if (slots_[size_t(i)].type != -1) continue;
        slotLoad(i, {type, count, 0}, actor);
        emptyCount();
        return true;
    }

    return false;
}

}  // namespace rabbids
