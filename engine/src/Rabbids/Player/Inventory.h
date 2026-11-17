#pragma once

#include <array>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

// Inventory: rabbids::Inventory, the player's inventory AI (PlayerInventory.obj). It maps each item type to its
// pickup prefab, keeps one live copy of the pickup of each type the player has held, and forwards the counts and
// the slots to the GamePad inventory application (AppInventory). docs/gameplay/inventory.md 2.1.
//
// rabbids::Inventory (hash 0xC8BAFFAE, size 0x590, registration 0x1024A8A0, constructor 0x10249D80,
// vtable 0x10344B78): the player's inventory, PlayerInventory.obj's AI, copied by the actor's spawn
// (PA+0xDB0). It knows each item type's pickup prefab and keeps one live copy of the pickup of each
// type it has held (the item's instance: for a weapon, the weapon the player holds); its counts are
// the GamePad's inventory application's (rabbids::AppInventory, +0x580). docs/gameplay/inventory.md
// 2.1.
namespace Rabbids {

struct WeaponStats;

class AppInventory;
class Weapon_Entity;
struct InventoryLayout;
struct Player;

class Inventory final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::Inventory";

    explicit Inventory(const reflx::View& values);

    // 0x10053670: a gun type's ammunition (−1 for another type)
    static i32 ammunitionTypeOf(i32 weaponType);

    // 0x1024A5F0: the game player (+0x58C) and, with one, the DRC manager's inventory application
    // (+0x580, 0x102AAB80(0xC)), which keeps this inventory (its +0x90C) [I: where the application
    // takes it, 0x101F7F80 / 0x101F9610, set here]
    void playerSet(Player* player);
    AppInventory* application() const { return app_; }

    // 0x1024A110 / 0x1024A1C0: an item added (the template's stack size or clip for countMax −1 or
    // a weapon or ammunition type; the application's add, then the type's instance). The DLL returns
    // nothing; the count the application placed (0 without it) is returned for the tools
    i32 add(i32 type, const Gear::Mat4& matrix, i32 count, i32 countMax, bool notice);
    i32 add(i32 type, i32 count, i32 countMax, bool notice);

    // 0x1024A290: `count` of `type` fits
    bool fits(i32 type, i32 count) const;

    // 0x10249EC0: the instance of `type` (its index in m_InventoryItems): the existing one, else the
    // type's pickup prefab duplicated into the first free entry or a new one; −1 without a prefab.
    // (Its save's part, 0x101BB530 with `flag` (`notice`), and the game player's 0x10199D90: [I] not mirrored;
    // the game player's 0x1019A820 / 0x1019A280 for 0x208 / 0x209 neither)
    i32 itemInstance(i32 type, bool notice);

    // 0x1024A360: the index of `type`'s instance, −1 none
    i32 indexOf(i32 type) const;

    // 0x1024A320: the first instance's index that's a weapon (0..0x56), −1 none
    i32 firstWeapon() const;

    // m_InventoryItems' entry: its type and its pickup's object (SCR_ObjRefResolve), null when gone
    // 0x1024A3A0: the instances whose type is within [firstType, lastType]
    i32 countInRange(i32 firstType, i32 lastType) const {
        i32 count = 0;

        for (const auto& item : m_InventoryItems)
            if (firstType <= item.type && item.type <= lastType) count++;

        return count;
    }

    i32 itemType(i32 index) const { return m_InventoryItems[size_t(index)].type; }
    i32 itemCount() const { return i32(m_InventoryItems.size()); }
    OBJ* itemObject(i32 index) const;

    // The weapon of an instance: its pickup's (0x100D9000) item instance (0x10169600)'s
    // Weapon_Entity (0x100D9140); null without
    Weapon_Entity* weaponOf(i32 index) const;

    // 0x1024A3E0 / 0x1024A4C0: the index of the next melee weapon's / previous gun's instance (the
    // application's 0x101F70A0 / 0x101F74B0), −1 none
    i32 nextMelee() const;
    i32 previousGun() const;

    // 0x1024A450: the template's pickup's m_Pickable_CapacityCount / _CapacityMax (left as they are
    // without a template)
    void pickableCapacity(i32 type, i32* count, i32* countMax) const;

    // The type's template's PickableObject (0x1024A530, 0x100D9000): false without one; its
    // m_Pickable_CapacityCount / _CapacityMax, and whether its item instance has a weapon (0x10169600,
    // 0x100D9140) and that weapon's clip capacity (WE+0x4B0). [I] Read off the models' values: a model
    // has no instance here (ai::EngineInterface::modelValuesRead), and the template's item instance
    // the original makes and keeps isn't made (docs/deviations.md T71)
    bool templatePickable(i32 type, i32* count, i32* countMax, bool* weapon, i32* capacity) const;

    // The type's template's pickup's weapon's statistics (0x1024A530, 0x100D9000, 0x10169600,
    // 0x100D9140: the inventory's information reads that weapon instance's 0x10054750, 0x10054950,
    // 0x10054E40 and 0x10054630); false without a template, its pickup or a Weapon_Entity. [I] Read
    // off the weapon model's values, as above, with the perks the instance would hold (templatePerks)
    bool templateWeaponStats(i32 type, WeaponStats* out) const;

    // The perks a weapon template's instance holds (0x10169600's item instance; the kit's weapons'
    // own the workbench lists): its init (0x10059B80) with a game player sets each one it can have of
    // a weapon type 1..0x16 as the player's bit says (0x1019A240 → 0x100543C0), and the bit's set
    // (0x10199E40) and the workbench (0x1021FA00, 0x1021E310) keep it so. [I] The instances aren't
    // made here (docs/deviations.md T71 (3)): `stats`, read off the model's values, takes the bits
    static void templatePerks(WeaponStats& stats, const Player* player);

    // The inventory's game player (+0x58C), else player 0 (the original's instances take
    // 0x102DB660's first live player)
    const Player* gamePlayer() const;

    // The type's template's PickableObject's m_Pickable_HealRatio (+0x444) and m_Pickable_HealProba
    // (+0x448, a curve, null without) (0x1024A530, 0x100D9000); false without one. [I] Read off the
    // model's values, as above
    bool templateHeal(i32 type, f32* ratio, MathCurve** proba) const;

    // 0x1024A530: the type's pickup prefab (m_InventoryItemsTemplate), null without
    OBJ* itemTemplate(i32 type) const;

    // 0x1024A570: the current type's slot's count (−1 without an application)
    i32 currentCount() const;

    // 0x1024A590: the count of a weapon type's ammunition (0x10053670 → the application's 0x101F6CD0)
    i32 ammunitionOf(i32 weaponType) const;

    // 0x1024A300: the count of an ammunition type over the slots in use (0x101F68B0); 0 without an
    // application
    i32 ammunitionCount(i32 type) const;

    // 0x1024A5C0: a count of `type` (0x101F6E30)
    bool has(i32 type) const;

    // 0x1024A2E0: a shot: the equipped slot's count − 1
    bool shotTaken();

    // 0x1024A630: `rounds` rounds of the equipped weapon's ammunition moved into its slot (0x101F9240), the
    // ammunition's instance forgotten once none is left (0x1024A6C0); false without
    bool transfer(i32 rounds);
    i32 mountedWeaponReload(i32 current, i32 capacity);  // 0x1024A2C0

    // 0x1024A6C0: the instance of `type` forgotten (its entry's type −1)
    void forget(i32 type);

    // 0x1024A710: forget the entry at index, then remove type from the application.
    void remove(i32 type, i32 index);

    // 0x1024A7A0: the save's layout loaded (the application's 0x101F9610)
    void load(const InventoryLayout& layout);

    // 0x1024A7E0: the weapon type armed made the equipped slot (0x101FA450)
    void equip(i32 type);

    // 0x1024A800: the current type (0x101FA470)
    void currentSet(i32 type, bool forward);

    // +0x584 (0x10249D80 clears it): the GamePad inventory's reload pick, set by the screen's use of an
    // ammunition slot (0x101F8B30, 0x101F8D25) and read, then cleared, by the weapon controller's reload
    // request (0x100F1D8B, 0x100F3803)
    bool reloadPick() const { return reloadPick_; }
    void reloadPickSet(bool on) { reloadPick_ = on; }

private:
    struct Template {
        i32 type = -1;   // m_ItemType (+0)
        u32 prefab = 0;  // m_ItemTemplate (+4)
    };

    struct Item {
        i32 type = -1;           // m_ItemType (+0)
        OBJRef* item = nullptr;  // m_Item (+4): the pickup's copy
    };

    // The reflected template array's size (0x1024A8A0: 112 entries of {m_ItemType, m_ItemTemplate})
    static constexpr size_t kItemTemplateCount = 112;

    std::array<Template, kItemTemplateCount> m_InventoryItemsTemplate{};  // m_InventoryItemsTemplate (+0x30)
    std::vector<Item> m_InventoryItems;                                   // m_InventoryItems (+0x570)
    AppInventory* app_ = nullptr;                                         // +0x580
    bool reloadPick_ = false;                                             // +0x584
    Player* player_ = nullptr;                                            // +0x58C
};

}  // namespace Rabbids
