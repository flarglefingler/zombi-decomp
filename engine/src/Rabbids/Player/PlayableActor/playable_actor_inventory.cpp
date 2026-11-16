// rabbids::PlayableActor's inventory (docs/gameplay/inventory.md 3, 4): its creation and the save's
// state at the spawn (0x100E2BD0), the selection (0x100E6BE0) and the wheel's (0x100E6B20,
// 0x100E6B80), behaviour 0x26's weapon (0x100E5740), the switch's end (0x100E6AC0).
#include "Rabbids/Behaviours/Player/behaviour_weapon_current.h"
#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"

namespace rabbids {

namespace {
constexpr i32 kTakeIn = 0x31, kTakeInFromAim = 0x36, kTakeOut = 0x1E;
}

void PlayableActor::inventoryCreate() {
    // 0x100E2BD0's start: m_BackPack_Inventory_Template (+0x914), a copy for a copied actor
    // (OBJ_Duplicate), +0xDAC; its rabbids::Inventory (0x100D8D80) +0xDB0; then its game player
    // (0x1024A5F0 with +0x328). Without a template, none
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* model =
        m_BackPack_Inventory_Template ? g_ai_EngineInterface->objectGet(m_BackPack_Inventory_Template) : nullptr;
    if (!model) {
        inventory_ = nullptr;
        return;
    }

    inventoryObject_ = ai.OBJ_IsDuplicated(object) != 0 ? ai.OBJ_Duplicate(model) : model;
    inventory_ = instanceOf<Inventory>(inventoryObject_);
    if (inventory_) inventory_->playerSet(player_);
}

void PlayableActor::inventoryLoad(const InventoryLayout& layout) {
    // 0x101BE380's inventory part: with an Inventory, 0x1024A7A0(the state's layout, its current item)
    if (inventory_) inventory_->load(layout);
}

void PlayableActor::inventorySpawned() {
    // 0x100E2BD0's end, after the placement: the campaign's Browning (type 1; 2 in the versus modes)
    // in the inventory (0x1024A360): behaviour 0x26 (0x100D85B0) with (1, 0) (0x10105F60) started
    // resumably (0x10253DA0)
    if (!inventory_ || inventory_->indexOf(1) < 0) return;
    BehaviourHandle h;
    startResumable(h, std::make_unique<BehaviourWeaponCurrent>(1, 0));
}

void PlayableActor::selectWeapon(i32 type, bool forward) {
    // 0x100E6BE0
    const i32 i = inventory_ ? inventory_->indexOf(type) : -1;  // 0x1024A360
    Weapon_Entity* w = i >= 0 ? inventory_->weaponOf(i) : nullptr;
    const i32 t = w ? type : -1;

    if (inventory_) inventory_->currentSet(t, forward);  // 0x1024A800
    if (w) {
        // The clip from the current type's slot (0x1024A570), unless the unlimited ammunition (off in
        // retail) or an endless clip
        const i32 n = inventory_->currentCount();
        if (w->clipCapacity() != -1) w->clipSet(n);
        if (u32(t - 1) < 0x16) {
            weaponPickedIndex_ = i;  // +0xDD0
            weaponPicked_ = w;       // +0xDCC

            // With a game player (+0x328), the weapon's six perks as its bits say (0x1019A240 →
            // 0x10054460: each one the weapon can have set or cleared, the pass each time)
            if (player_)
                for (u32 perk = 0; perk < 6; perk++) w->perkSet(perk, player_->perkIs(t, perk));
        }
    }

    weaponIndex_ = i;      // +0xDDC
    weaponSelected_ = w;   // +0xDD8
    switchWeapon();        // 0x100E6890
}

void PlayableActor::weaponRemove(i32 index) {
    // 0x100E66C0
    if (weaponIndex_ == index && weaponIndex_ >= 0) selectWeapon(-1, true);
}

void PlayableActor::selectNextMelee() {
    // 0x100E6B20
    if (!inventory_) return;
    if (weaponIndex_ == -1) {
        weaponIndex_ = inventory_->firstWeapon();  // 0x1024A320
        if (weaponIndex_ == -1) return;
    }

    const i32 i = inventory_->nextMelee();  // 0x1024A3E0
    if (i != -1) selectWeapon(inventory_->itemType(i), true);
}

void PlayableActor::selectPreviousGun() {
    // 0x100E6B80
    if (!inventory_) return;
    if (weaponIndex_ == -1) {
        weaponIndex_ = inventory_->firstWeapon();
        if (weaponIndex_ == -1) return;
    }

    const i32 i = inventory_->previousGun();  // 0x1024A4C0
    if (i != -1) selectWeapon(inventory_->itemType(i), false);
}

void PlayableActor::weaponPrepare(i32 type, bool select, bool sound) {
    // 0x100E5740
    bool held = false;
    if (weaponIndex_ != -1 && weaponSelected_ && inventory_ && inventory_->itemType(weaponIndex_) == type) {
        // 0x10051050 on the weapon selected: its HUD state unless an infinite reserve
        if (weaponSelected_->reserveCapacity() != -1) weaponSelected_->hudStateUpdate();
        switch (type) {
            case 1:
            case 2:
            case 3:
            case 10:
            case 0xB:
            case 0xC:
            case 0xD:
            case 0xE:
            case 0xF:
            case 0x10:
            case 0x11:
            case 0x12:
            case 0x13:
            case 0x14:
            case 0x54:
                held = true;
                break;
            default:
                return;  // (the others: neither the sound nor the selection)
        }
    }

    if (sound) {
        SoundInstanceList l{{0}, 0};
        playSound(0x14, l, -1, -1, 0);  // vt+0x98
    }

    if (select && !held) selectWeapon(type, true);
}

bool PlayableActor::switchOver() const {
    // 0x100E6AC0: not lowering (49, 54); the take-out (30) neither pending nor playing
    const HumanPuppet* p = puppet();
    const i32 a = p ? p->actions().action() : -1;
    if (a == kTakeIn || a == kTakeInFromAim) return false;
    if (a != kTakeOut) return true;

    return !p->actions().pending(kTakeOut) && p->actions().notPlaying(kTakeOut);
}

bool PlayableActor::weaponGive(u32 entityKey, i32 clip, i32 reserve) {
    // Tools only, not the game's (docs/deviations.md 7): the weapon's type (its entity's
    // m_WeaponType) put in the first free slot with `clip` rounds (-1: full) and its ammunition's
    // `reserve` in stacks of its pickup's size after it, each loaded as a save's layout loads a slot
    // (the clamps, the type's instance, 0x101F9610), then the selection (0x100E6BE0) and its switch
    // at once
    OBJ* model = g_ai_EngineInterface->objectGet(entityKey);
    if (!model || !inventory_ || !inventory_->application()) return false;
    i32 type = -1;

    for (i64 i = 0; type == -1; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(model, 0x45, i);
        if (!m) break;
        const char* c = g_ai_EngineInterface->modelClassNameGet(m);
        if (!c) continue;
        const std::string_view name(c);
        if (name != Weapon_Entity::kClassName && name != "rabbids::Weapon_Entity_HandToHand" &&
            name != "rabbids::Weapon_Entity_Disposable")
            continue;
        g_ai_EngineInterface->modelValuesRead(
            m,
            [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                const reflx::Reflected r(*instance, defaults);
                *static_cast<i32*>(context) = r.view().i32Field("m_WeaponType").value_or(-1);
            },
            &type);
        if (type == -1) break;
    }

    if (type == -1) return false;
    AppInventory& app = *inventory_->application();
    if (!app.slotPut(type, clip)) return false;
    const i32 ammo = Weapon_Entity::ammunitionOf(type);
    if (0 < reserve && u32(ammo - 0x65) < 10) {
        i32 max = 0;
        inventory_->pickableCapacity(ammo, nullptr, &max);
        if (max < 1) max = reserve;
        for (i32 left = reserve; 0 < left; left -= max) app.slotPut(ammo, left < max ? left : max);
    }

    selectWeapon(type, true);
    return true;
}

}  // namespace rabbids
