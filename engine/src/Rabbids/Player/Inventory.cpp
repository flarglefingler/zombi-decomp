#include "Rabbids/Player/Inventory.h"

#include "Rabbids/Library/ClassRegistration.h"
#include "Rabbids/Math/Curves.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/AppInventory.h"
#include "Rabbids/Gameplay/Loot/PickableObject.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Weapon_Entity/Weapon_Entity.h"
#include "Rabbids/Weapons/weapon_stats.h"

// Inventory (source): rabbids::Inventory's methods (class comment in Inventory.h). The instance list is the
// pickups' copies by item type; the counts and the slots belong to the GamePad inventory application
// (AppInventory), which the inventory forwards to. The file-local helpers at the top read what the original
// reads off a type's template pickup (PickableObject's capacities and heal values, the weapon's statistics
// and clip capacity) from the model's values, since a model has no instance here (docs/deviations.md T71).
// docs/gameplay/inventory.md.

namespace Rabbids {

namespace {

// Item types (docs/gameplay/inventory.md, Item types): the weapons are 0..0x55 (0x1024A320 looks below 0x57), the
// ammunition types are 100..111 and each weapon type maps to one of 101..110.
constexpr u32 kWeaponTypeCount = 0x55;     // the weapon types 1..0x55 (0x1024A110)
constexpr i32 kFirstNonWeaponType = 0x57;  // item types below this one are weapons (0x1024A110, 0x1024A320)
constexpr u32 kPerkWeaponTypeEnd = 0x17;   // the weapon types 1..0x16 take their perks from the player (0x10059B80)
constexpr i32 kFirstAmmunitionType = 100;  // 0x1024A630: the equipped slot's ammunition lies in 100..111 ...
constexpr u32 kAmmunitionTypeCount = 0xC;  // ... twelve types

// The ammunition item types (101..110) that ammunitionTypeOf returns.
constexpr i32 kAmmunition101 = 0x65;
constexpr i32 kAmmunition102 = 0x66;
constexpr i32 kAmmunition103 = 0x67;
constexpr i32 kAmmunition104 = 0x68;
constexpr i32 kAmmunition106 = 0x6A;
constexpr i32 kAmmunition107 = 0x6B;
constexpr i32 kAmmunition108 = 0x6C;
constexpr i32 kAmmunition109 = 0x6D;
constexpr i32 kAmmunition110 = 0x6E;

// The throwable weapon types, which count as their own ammunition (0x10053670).
constexpr i32 kGrenadeType = 0x51;
constexpr i32 kMolotovType = 0x52;
constexpr i32 kFlareType = 0x55;
constexpr i32 kMineTrapType = 0x12F;  // the mine (AI_MineTrap's weapon, docs/gameplay/throwables.md)

// [I] Two weapon types the docs do not name: 0x10053670 returns each unchanged as its own ammunition.
constexpr i32 kOwnAmmunitionType53 = 0x53;
constexpr i32 kOwnAmmunitionType12E = 0x12E;

// The Prepper Pad's upgrade items (0x10249EC0): 0x209, the workbench's Prepper Pad, sets pad level 2; 0x208 adds one
// level, clamped to 0..5 (docs/gameplay/inventory.md 2.1, docs/gameplay/pad_upgrades.md).
constexpr i32 kPrepperPadLevelUpItem = 0x208;
constexpr i32 kPrepperPadItem = 0x209;
constexpr i32 kPrepperPadFirstLevel = 2;
constexpr i32 kPrepperPadMaxLevel = 5;

// OBJ_MDFGet's class of an object's AI modifier (0x6DBA50): the models' reflected instances.
constexpr i64 kAiModifierClass = 0x45;

}  // namespace

i32 Inventory::ammunitionTypeOf(i32 weaponType) {
    // 0x10053670: weapon type -> ammunition type (101..110), the throwables their own type, −1 for the others.
    switch (weaponType) {
        case 1:
        case 0xE:
            return kAmmunition101;

        case 2:
        case 0xF:
        case 0x10:
            return kAmmunition102;

        case 3:
        case 0x54:
            return kAmmunition103;

        case 4:
            return kAmmunition104;

        case 10:
            return kAmmunition110;

        case 0xB:
        case 0xC:
            return kAmmunition106;

        case 0xD:
            return kAmmunition108;

        case 0x11:
        case 0x12:
            return kAmmunition109;

        case 0x13:
        case 0x14:
            return kAmmunition107;

        case kGrenadeType:
            return kGrenadeType;

        case kMolotovType:
            return kMolotovType;

        case kOwnAmmunitionType53:
            return kOwnAmmunitionType53;

        case kFlareType:
            return kFlareType;

        case kOwnAmmunitionType12E:
            return kOwnAmmunitionType12E;

        case kMineTrapType:
            return kMineTrapType;

        default:
            return -1;
    }
}

namespace {

// A model object's PickableObject's values (the original reads the model's instance, 0x100D9000; a
// model has no instance here: ai::EngineInterface::modelValuesRead, docs/deviations.md T71)
struct PickableValues {
    bool read = false;
    i32 count = 0;
    i32 countMax = 0;
    u32 templateItem = 0;
    f32 healRatio = 0;  // m_Pickable_HealRatio (+0x444)
    u32 healProba = 0;  // m_Pickable_HealProba (+0x448), a curve
};

PickableValues pickableValues(OBJ* model) {
    PickableValues values;
    if (!model) return values;

    for (i64 i = 0;; i++) {
        MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(model, kAiModifierClass, i);
        if (!modifier) break;

        const char* className = g_ai_EngineInterface->modelClassNameGet(modifier);

        // 0x100D9000 accepts PickableObject subclasses (the mine is AI_Trap's subclass).
        if (!className || (std::string_view(className) != PickableObject::kClassName &&
                           std::string_view(className) != "rabbids::AI_Trap" &&
                           std::string_view(className) != "rabbids::AI_MineTrap"))
            continue;

        g_ai_EngineInterface->modelValuesRead(
            modifier,
            [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                auto& out = *static_cast<PickableValues*>(context);
                const reflx::Reflected reflected(*instance, defaults);
                const auto pickable = reflected.view().base(PickableObject::kClassName);

                out.count = pickable.i32Field("m_Pickable_CapacityCount").value_or(0);
                out.countMax = pickable.i32Field("m_Pickable_CapacityMax").value_or(0);
                out.templateItem = pickable.keyField("m_TemplateItem_Reference").value_or(0);
                out.healRatio = pickable.f32Field("m_Pickable_HealRatio").value_or(0.0f);
                out.healProba = pickable.keyField("m_Pickable_HealProba").value_or(0);
                out.read = true;
            },
            &values);

        break;
    }

    return values;
}

// A weapon template's clip capacity (WE+0x4B0 of the instance the original makes on the template's
// pickup, 0x10169600 → 0x100D9140): its init's perks' pass (0x10054F80) leaves
// m_Projectile_ClipCapacity_Perk with the clip capacity perk (it can be had, and on or forced),
// else m_Projectile_ClipCapacity (firearms.md 2.2). [I] Read off the weapon's values with the
// perks the instance would hold (Inventory::templatePerks); false without a Weapon_Entity
bool weaponCapacity(u32 weaponKey, const Player* player, i32* out) {
    OBJ* model = weaponKey ? g_ai_EngineInterface->objectGet(weaponKey) : nullptr;
    if (!model) return false;

    for (i64 i = 0;; i++) {
        MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(model, kAiModifierClass, i);
        if (!modifier) break;

        const char* className = g_ai_EngineInterface->modelClassNameGet(modifier);
        if (!className) continue;

        const std::string_view name(className);
        if (name != "rabbids::Weapon_Entity" && name != "rabbids::Weapon_Entity_HandToHand" &&
            name != "rabbids::Weapon_Entity_Disposable")
            continue;

        WeaponStats stats;
        if (!g_ai_EngineInterface->modelValuesRead(
                modifier,
                [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                    const reflx::Reflected reflected(*instance, defaults);
                    *static_cast<WeaponStats*>(context) = WeaponStats::read(reflected.view());
                },
                &stats))
            return false;

        Inventory::templatePerks(stats, player);
        *out = i32(stats.perks.passActive(WeaponPerkForUpdagrade::kClipCapacity) ? stats.clipCapacityPerk
                                                                                 : stats.clipCapacity);

        return true;
    }

    return false;
}

// A weapon model's statistics (WeaponStats over its Weapon_Entity's values); false without one
bool weaponStats(u32 weaponKey, WeaponStats* out) {
    OBJ* model = weaponKey ? g_ai_EngineInterface->objectGet(weaponKey) : nullptr;
    if (!model) return false;

    for (i64 i = 0;; i++) {
        MDF* modifier = g_AIFunctionTable->OBJ_MDFGet(model, kAiModifierClass, i);
        if (!modifier) break;

        const char* className = g_ai_EngineInterface->modelClassNameGet(modifier);
        if (!className) continue;

        const std::string_view name(className);
        if (name != "rabbids::Weapon_Entity" && name != "rabbids::Weapon_Entity_HandToHand") continue;

        return g_ai_EngineInterface->modelValuesRead(
            modifier,
            [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                const reflx::Reflected reflected(*instance, defaults);
                *static_cast<WeaponStats*>(context) = WeaponStats::read(reflected.view());
            },
            out);
    }

    return false;
}

}  // namespace

void Inventory::templatePerks(WeaponStats& stats, const Player* player) {
    // The instance's init (0x10059B80) with a game player (0x102DB660): each perk it can have
    // (0x100545C0) of a weapon type 1..0x16 on as the player's bit says (0x1019A240 → 0x100543C0);
    // the player's bit set later sets it too (0x10199E40 → 0x10054460(perk, 1))
    if (!player || stats.weaponType == 0 || u32(stats.weaponType) >= kPerkWeaponTypeEnd) return;

    for (u32 i = 0; i < WeaponPerkForUpdagrade::kPerks; i++)
        if (stats.canHave(i)) stats.perks.perks[i].onWeapon = player->perkIs(stats.weaponType, i);
}

const Player* Inventory::gamePlayer() const {
    // The inventory's game player, else player 0 (0x102DB660's first)
    if (player_) return player_;

    const PlayerManager* manager = PlayerManager::instance();

    return manager ? manager->player(0) : nullptr;
}

Inventory::Inventory(const reflx::View& values) {
    // 0x1024A8A0: m_InventoryItemsTemplate (+0x30, 112 × {m_ItemType, m_ItemTemplate}); the
    // constructor 0x10249D80 empties m_InventoryItems, +0x580..+0x58C
    const size_t count = values.arraySize("m_InventoryItemsTemplate");

    for (size_t i = 0; i < count && i < m_InventoryItemsTemplate.size(); i++) {
        const reflx::View entry = values.element("m_InventoryItemsTemplate", i);
        m_InventoryItemsTemplate[i].type = entry.i32Field("m_ItemType").value_or(-1);
        m_InventoryItemsTemplate[i].prefab = entry.keyField("m_ItemTemplate").value_or(0);
    }
}

void Inventory::playerSet(Player* player) {
    // 0x1024A5F0
    player_ = player;

    if (DRCManager* drcManager = DRCManager::instance(); drcManager && player) {
        if (auto* application = dynamic_cast<AppInventory*>(drcManager->application(DRCManager::kInventory))) {
            app_ = application;
            application->inventorySet(this);
        }
    }
}

OBJ* Inventory::itemTemplate(i32 type) const {
    // 0x1024A530: the first template of the type, its prefab (null without)
    for (const Template& entry : m_InventoryItemsTemplate)
        if (entry.type == type) return entry.prefab ? g_ai_EngineInterface->objectGet(entry.prefab) : nullptr;

    return nullptr;
}

void Inventory::pickableCapacity(i32 type, i32* count, i32* countMax) const {
    // 0x1024A450: the first template of the type; its pickup's m_Pickable_CapacityCount / _Max
    for (const Template& entry : m_InventoryItemsTemplate) {
        if (entry.type != type) continue;

        const PickableValues values =
            pickableValues(entry.prefab ? g_ai_EngineInterface->objectGet(entry.prefab) : nullptr);

        if (values.read) {
            if (count) *count = values.count;
            if (countMax) *countMax = values.countMax;
        }

        return;
    }
}

bool Inventory::templatePickable(i32 type, i32* count, i32* countMax, bool* weapon, i32* capacity) const {
    OBJ* prefab = itemTemplate(type);
    const PickableValues values = pickableValues(prefab);
    if (!values.read) return false;

    if (count) *count = values.count;
    if (countMax) *countMax = values.countMax;

    i32 clipCapacity = -1;
    const bool isWeapon = values.templateItem && weaponCapacity(values.templateItem, gamePlayer(), &clipCapacity);
    if (weapon) *weapon = isWeapon;
    if (capacity) *capacity = clipCapacity;

    return true;
}

bool Inventory::templateWeaponStats(i32 type, WeaponStats* out) const {
    const PickableValues values = pickableValues(itemTemplate(type));
    if (!values.read || !values.templateItem || !weaponStats(values.templateItem, out)) return false;

    templatePerks(*out, gamePlayer());

    return true;
}

bool Inventory::templateHeal(i32 type, f32* ratio, MathCurve** proba) const {
    const PickableValues values = pickableValues(itemTemplate(type));
    if (!values.read) return false;

    *ratio = values.healRatio;
    *proba = values.healProba ? curveGet(values.healProba) : nullptr;

    return true;
}

i32 Inventory::add(i32 type, const Gear::Mat4& matrix, i32 count, i32 countMax, bool notice) {
    // 0x1024A110: countMax −1 or a weapon type (1..0x55): the template's pickup's: a weapon's
    // (below 0x57) its instance's clip capacity, else m_Pickable_CapacityMax
    if (countMax == -1 || u32(type - 1) < kWeaponTypeCount) {
        i32 pickupCountMax = 0;
        i32 clipCapacity = -1;
        bool weapon = false;

        if (templatePickable(type, nullptr, &pickupCountMax, &weapon, &clipCapacity)) {
            if (type < kFirstNonWeaponType) {
                if (weapon) countMax = clipCapacity;
            } else {
                countMax = pickupCountMax;
            }
        }
    }

    // (the minimum compared unsigned, as the DLL's: a countMax of −1 leaves the count)
    const i32 placed = app_ ? app_->add(type, matrix, u32(count) < u32(countMax) ? count : countMax, countMax) : 0;

    itemInstance(type, notice);  // 0x10249EC0

    return placed;
}

i32 Inventory::add(i32 type, i32 count, i32 countMax, bool notice) {
    // 0x1024A1C0: as 0x1024A110 with the identity (DAT_1035C090) for the matrix
    return add(type, Gear::Mat4::identity(), count, countMax, notice);
}

bool Inventory::fits(i32 type, i32 count) const {
    // 0x1024A290
    return app_ && app_->fits(type, count);
}

i32 Inventory::itemInstance(i32 type, bool notice) {
    // 0x10249EC0. (With `flag`, the save's 0x101BB530: a read, unused.) With the game player (+0x58C)
    // the item seen (0x10199D90, its notice with `flag`); 0x209 calls the game player's
    // 0x1019A820(2), and 0x208 calls 0x1019A280(1), which clamps the existing level plus one to [0, 5].
    if (player_ && type >= 0) player_->itemSeen(type, notice);

    if (type == kPrepperPadLevelUpItem || type == kPrepperPadItem) {
        if (PlayerManager* manager = PlayerManager::instance()) {
            if (Player* player = manager->player(0)) {
                player->drcLevelSet(type == kPrepperPadItem ? kPrepperPadFirstLevel
                                                            : std::clamp(player->drcLevel + 1, 0, kPrepperPadMaxLevel));
            }
        }
    }

    const ai::AIFunctionTable& aiTable = *g_AIFunctionTable;

    // The existing instance of the type, and the first free entry on the way.
    i32 freeIndex = -1;
    for (size_t i = 0; i < m_InventoryItems.size(); i++) {
        if (m_InventoryItems[i].type == type) return i32(i);

        if (freeIndex == -1 && m_InventoryItems[i].type == -1) freeIndex = i32(i);
    }

    // None: the type's pickup prefab duplicated into the free entry, else into a new one.
    OBJ* prefab = itemTemplate(type);
    if (!prefab) return -1;

    OBJ* copy = aiTable.OBJ_Duplicate(prefab);
    OBJRef* reference = copy ? aiTable.OBJ_ObjRefGet(copy) : nullptr;

    if (freeIndex != -1) {
        m_InventoryItems[size_t(freeIndex)] = {type, reference};

        return freeIndex;
    }

    m_InventoryItems.push_back({type, reference});

    // (the DLL returns the old count, as it was before the new entry: the index it took)
    return i32(m_InventoryItems.size()) - 1;
}

i32 Inventory::indexOf(i32 type) const {
    // 0x1024A360
    if (type == -1) return -1;

    for (size_t i = 0; i < m_InventoryItems.size(); i++)
        if (m_InventoryItems[i].type == type) return i32(i);

    return -1;
}

i32 Inventory::firstWeapon() const {
    // 0x1024A320
    for (size_t i = 0; i < m_InventoryItems.size(); i++)
        if (-1 < m_InventoryItems[i].type && m_InventoryItems[i].type < kFirstNonWeaponType) return i32(i);

    return -1;
}

OBJ* Inventory::itemObject(i32 index) const {
    if (index < 0 || size_t(index) >= m_InventoryItems.size() || !m_InventoryItems[size_t(index)].item) return nullptr;

    return g_AIFunctionTable->SCR_ObjRefResolve(m_InventoryItems[size_t(index)].item);
}

Weapon_Entity* Inventory::weaponOf(i32 index) const {
    // The selection's chain (0x100E6BE0): the pickup's PickableObject (0x100D9000), its item
    // instance (0x10169600), its Weapon_Entity (0x100D9140)
    OBJ* pickup = itemObject(index);
    PickableObject* pickable = pickup ? instanceOf<PickableObject>(pickup) : nullptr;
    OBJ* item = pickable ? pickable->itemInstance() : nullptr;

    return item ? instanceOf<Weapon_Entity>(item) : nullptr;
}

i32 Inventory::nextMelee() const {
    // 0x1024A3E0 (the game flags' bit 6, 0x101F71C0: [I] 0)
    if (!app_) return -1;

    const i32 type = app_->nextMelee();

    return type == -1 ? -1 : indexOf(type);
}

i32 Inventory::previousGun() const {
    // 0x1024A4C0
    if (!app_) return -1;

    const i32 type = app_->previousGun();

    return type == -1 ? -1 : indexOf(type);
}

i32 Inventory::currentCount() const {
    // 0x1024A570
    return app_ ? app_->currentCount() : -1;
}

i32 Inventory::ammunitionOf(i32 weaponType) const {
    // 0x1024A590 (the application isn't tested: [I] always there with the player)
    return app_ ? app_->ammunition(ammunitionTypeOf(weaponType)) : 0;
}

i32 Inventory::ammunitionCount(i32 type) const {
    // 0x1024A300
    return app_ ? app_->ammunitionTotal(type) : 0;
}

bool Inventory::has(i32 type) const {
    // 0x1024A5C0
    return app_ && 0 < app_->countOf(type);
}

bool Inventory::shotTaken() {
    // 0x1024A2E0
    return app_ && app_->shotTaken();
}

i32 Inventory::mountedWeaponReload(i32 current, i32 capacity) {
    // 0x1024A2C0: no inventory application returns zero.
    return app_ ? app_->mountedWeaponReload(current, capacity) : 0;
}

bool Inventory::transfer(i32 rounds) {
    // 0x1024A630: the equipped slot's type's ammunition (0x10053510), 100..111 only
    if (!app_) return false;

    const i32 slot = app_->equipped();
    const i32 type = slot == -1 ? -1 : app_->slot(slot).type;
    const i32 ammunition = Weapon_Entity::ammunitionOf(type);  // 0x10053510

    if (u32(ammunition - kFirstAmmunitionType) >= kAmmunitionTypeCount) return false;

    app_->transfer(ammunition, rounds);
    if (app_->countOf(ammunition) < 1) forget(ammunition);

    return true;
}

void Inventory::forget(i32 type) {
    // 0x1024A6C0
    if (type == -1) return;

    for (Item& item : m_InventoryItems)
        if (item.type == type) {
            item.type = -1;
            return;
        }
}

void Inventory::remove(i32 type, i32 index) {
    // 0x1024A710. indexOf is 0x1024A360; a quest item usually has no
    // inventory instance, but its application removal still runs.
    if (index >= 0 && size_t(index) < m_InventoryItems.size()) m_InventoryItems[size_t(index)].type = -1;

    if (app_) app_->itemRemove(type);
}

void Inventory::load(const InventoryLayout& layout) {
    // 0x1024A7A0
    if (app_) app_->load(layout);
}

void Inventory::equip(i32 type) {
    // 0x1024A7E0
    if (app_) app_->equip(type);
}

void Inventory::currentSet(i32 type, bool forward) {
    // 0x1024A800
    if (app_) app_->currentSet(type, forward);
}

}  // namespace Rabbids
