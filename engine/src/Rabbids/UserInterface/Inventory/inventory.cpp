#include "Rabbids/UserInterface/Inventory/inventory.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Math/curves.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Gameplay/Props/pickable_object.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Weapons/Weapon_Entity/weapon_entity.h"
#include "Rabbids/Weapons/weapon_stats.h"

namespace rabbids {

i32 Inventory::ammunitionTypeOf(i32 weaponType) {
    // 0x10053670
    switch (weaponType) {
        case 1:
        case 0xE:
            return 0x65;
        case 2:
        case 0xF:
        case 0x10:
            return 0x66;
        case 3:
        case 0x54:
            return 0x67;
        case 4:
            return 0x68;
        case 10:
            return 0x6E;
        case 0xB:
        case 0xC:
            return 0x6A;
        case 0xD:
            return 0x6C;
        case 0x11:
        case 0x12:
            return 0x6D;
        case 0x13:
        case 0x14:
            return 0x6B;
        case 0x51:
            return 0x51;
        case 0x52:
            return 0x52;
        case 0x53:
            return 0x53;
        case 0x55:
            return 0x55;
        case 0x12E:
            return 0x12E;
        case 0x12F:
            return 0x12F;
        default:
            return -1;
    }
}

namespace {

// A model object's PickableObject's values (the original reads the model's instance, 0x100D9000; a
// model has no instance here: ai::EngineInterface::modelValuesRead, docs/deviations.md T71)
struct PickableValues {
    bool read = false;
    i32 count = 0, max = 0;
    u32 templateItem = 0;
    f32 healRatio = 0;   // m_Pickable_HealRatio (+0x444)
    u32 healProba = 0;   // m_Pickable_HealProba (+0x448), a curve
};

PickableValues pickableValues(OBJ* model) {
    PickableValues v;
    if (!model) return v;
    for (i64 i = 0;; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(model, 0x45, i);
        if (!m) break;
        const char* c = g_ai_EngineInterface->modelClassNameGet(m);

        // 0x100D9000 accepts PickableObject subclasses (the mine is AI_Trap's subclass).
        if (!c || (std::string_view(c) != PickableObject::kClassName && std::string_view(c) != "rabbids::AI_Trap" &&
                   std::string_view(c) != "rabbids::AI_MineTrap"))
            continue;
        g_ai_EngineInterface->modelValuesRead(
            m,
            [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                auto& out = *static_cast<PickableValues*>(context);
                const reflx::Reflected r(*instance, defaults);
                const auto v = r.view().base(PickableObject::kClassName);

                out.count = v.i32Field("m_Pickable_CapacityCount").value_or(0);
                out.max = v.i32Field("m_Pickable_CapacityMax").value_or(0);
                out.templateItem = v.keyField("m_TemplateItem_Reference").value_or(0);
                out.healRatio = v.f32Field("m_Pickable_HealRatio").value_or(0.0f);
                out.healProba = v.keyField("m_Pickable_HealProba").value_or(0);
                out.read = true;
            },
            &v);

        break;
    }

    return v;
}

// A weapon template's clip capacity (WE+0x4B0 of the instance the original makes on the template's
// pickup, 0x10169600 → 0x100D9140): its init's perks' pass (0x10054F80) leaves
// m_Projectile_ClipCapacity_Perk with the clip capacity perk (it can be had, and on or forced),
// else m_Projectile_ClipCapacity (firearms.md 2.2). [I] Read off the weapon's values with the
// perks the instance would hold (Inventory::templatePerks); false without a Weapon_Entity
bool weaponCapacity(u32 weaponKey, const Player* gp, i32* out) {
    OBJ* model = weaponKey ? g_ai_EngineInterface->objectGet(weaponKey) : nullptr;
    if (!model) return false;

    for (i64 i = 0;; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(model, 0x45, i);
        if (!m) break;
        const char* c = g_ai_EngineInterface->modelClassNameGet(m);
        if (!c) continue;
        const std::string_view name(c);
        if (name != "rabbids::Weapon_Entity" && name != "rabbids::Weapon_Entity_HandToHand" &&
            name != "rabbids::Weapon_Entity_Disposable")
            continue;
        WeaponStats s;
        if (!g_ai_EngineInterface->modelValuesRead(
                m,
                [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                    const reflx::Reflected r(*instance, defaults);
                    *static_cast<WeaponStats*>(context) = WeaponStats::read(r.view());
                },
                &s))
            return false;
        Inventory::templatePerks(s, gp);
        *out = i32(s.perks.passActive(WeaponPerkForUpdagrade::kClipCapacity) ? s.clipCapacityPerk : s.clipCapacity);

        return true;
    }

    return false;
}

// A weapon model's statistics (WeaponStats over its Weapon_Entity's values); false without one
bool weaponStats(u32 weaponKey, WeaponStats* out) {
    OBJ* model = weaponKey ? g_ai_EngineInterface->objectGet(weaponKey) : nullptr;
    if (!model) return false;
    for (i64 i = 0;; i++) {
        MDF* m = g_AIFunctionTable->OBJ_MDFGet(model, 0x45, i);
        if (!m) break;
        const char* c = g_ai_EngineInterface->modelClassNameGet(m);
        if (!c) continue;
        const std::string_view name(c);
        if (name != "rabbids::Weapon_Entity" && name != "rabbids::Weapon_Entity_HandToHand") continue;

        return g_ai_EngineInterface->modelValuesRead(
            m,
            [](void* context, const reflx::Resource* instance, const reflx::Resource* defaults) {
                const reflx::Reflected r(*instance, defaults);
                *static_cast<WeaponStats*>(context) = WeaponStats::read(r.view());
            },
            out);
    }

    return false;
}

}  // namespace

void Inventory::templatePerks(WeaponStats& s, const Player* gp) {
    // The instance's init (0x10059B80) with a game player (0x102DB660): each perk it can have
    // (0x100545C0) of a weapon type 1..0x16 on as the player's bit says (0x1019A240 → 0x100543C0);
    // the player's bit set later sets it too (0x10199E40 → 0x10054460(perk, 1))
    if (!gp || s.weaponType == 0 || u32(s.weaponType) >= 0x17) return;
    for (u32 i = 0; i < WeaponPerkForUpdagrade::kPerks; i++)
        if (s.canHave(i)) s.perks.perks[i].onWeapon = gp->perkIs(s.weaponType, i);
}

const Player* Inventory::gamePlayer() const {
    // The inventory's game player, else player 0 (0x102DB660's first)
    if (player_) return player_;
    const PlayerManager* pm = PlayerManager::instance();
    return pm ? pm->player(0) : nullptr;
}

Inventory::Inventory(const reflx::View& values) {
    // 0x1024A8A0: m_InventoryItemsTemplate (+0x30, 112 × {m_ItemType, m_ItemTemplate}); the
    // constructor 0x10249D80 empties m_InventoryItems, +0x580..+0x58C
    const size_t n = values.arraySize("m_InventoryItemsTemplate");
    for (size_t i = 0; i < n && i < m_InventoryItemsTemplate.size(); i++) {
        const reflx::View e = values.element("m_InventoryItemsTemplate", i);
        m_InventoryItemsTemplate[i].type = e.i32Field("m_ItemType").value_or(-1);
        m_InventoryItemsTemplate[i].prefab = e.keyField("m_ItemTemplate").value_or(0);
    }
}

void Inventory::playerSet(Player* player) {
    // 0x1024A5F0
    player_ = player;
    if (DRCManager* d = DRCManager::instance(); d && player)
        if (auto* a = dynamic_cast<AppInventory*>(d->application(DRCManager::kInventory))) {
            app_ = a;
            a->inventorySet(this);
        }
}

OBJ* Inventory::itemTemplate(i32 type) const {
    // 0x1024A530: the first template of the type, its prefab (null without)
    for (const Template& t : m_InventoryItemsTemplate)
        if (t.type == type) return t.prefab ? g_ai_EngineInterface->objectGet(t.prefab) : nullptr;
    return nullptr;
}

void Inventory::pickableCapacity(i32 type, i32* count, i32* countMax) const {
    // 0x1024A450: the first template of the type; its pickup's m_Pickable_CapacityCount / _Max
    for (const Template& t : m_InventoryItemsTemplate) {
        if (t.type != type) continue;
        const PickableValues v = pickableValues(t.prefab ? g_ai_EngineInterface->objectGet(t.prefab) : nullptr);
        if (v.read) {
            if (count) *count = v.count;
            if (countMax) *countMax = v.max;
        }

        return;
    }
}

bool Inventory::templatePickable(i32 type, i32* count, i32* countMax, bool* weapon, i32* capacity) const {
    OBJ* prefab = itemTemplate(type);
    const PickableValues v = pickableValues(prefab);
    if (!v.read) return false;
    if (count) *count = v.count;
    if (countMax) *countMax = v.max;
    i32 c = -1;
    const bool w = v.templateItem && weaponCapacity(v.templateItem, gamePlayer(), &c);
    if (weapon) *weapon = w;
    if (capacity) *capacity = c;

    return true;
}

bool Inventory::templateWeaponStats(i32 type, WeaponStats* out) const {
    const PickableValues v = pickableValues(itemTemplate(type));
    if (!v.read || !v.templateItem || !weaponStats(v.templateItem, out)) return false;
    templatePerks(*out, gamePlayer());
    return true;
}

bool Inventory::templateHeal(i32 type, f32* ratio, MathCurve** proba) const {
    const PickableValues v = pickableValues(itemTemplate(type));
    if (!v.read) return false;
    *ratio = v.healRatio;
    *proba = v.healProba ? curveGet(v.healProba) : nullptr;

    return true;
}

i32 Inventory::add(i32 type, const core::Mat4& matrix, i32 count, i32 countMax, bool flag) {
    // 0x1024A110: countMax −1 or a weapon type (1..0x55): the template's pickup's: a weapon's
    // (below 0x57) its instance's clip capacity, else m_Pickable_CapacityMax
    if (countMax == -1 || u32(type - 1) < 0x55) {
        i32 max = 0, capacity = -1;
        bool weapon = false;
        if (templatePickable(type, nullptr, &max, &weapon, &capacity)) {
            if (type < 0x57) {
                if (weapon) countMax = capacity;
            } else {
                countMax = max;
            }
        }
    }

    // (the minimum compared unsigned, as the DLL's: a countMax of −1 leaves the count)
    const i32 placed = app_ ? app_->add(type, matrix, u32(count) < u32(countMax) ? count : countMax, countMax) : 0;
    itemInstance(type, flag);  // 0x10249EC0
    return placed;
}

i32 Inventory::add(i32 type, i32 count, i32 countMax, bool flag) {
    // 0x1024A1C0: as 0x1024A110 with the identity (DAT_1035C090) for the matrix
    return add(type, core::Mat4::identity(), count, countMax, flag);
}

bool Inventory::fits(i32 type, i32 count) const {
    // 0x1024A290
    return app_ && app_->fits(type, count);
}

i32 Inventory::itemInstance(i32 type, bool flag) {
    // 0x10249EC0. (With `flag`, the save's 0x101BB530: a read, unused.) With the game player (+0x58C)
    // the item seen (0x10199D90, its notice with `flag`); 0x209 calls the game player's
    // 0x1019A820(2), and 0x208 calls 0x1019A280(1), which clamps the existing level plus one to [0, 5].
    if (player_ && type >= 0) player_->itemSeen(type, flag);
    if (type == 0x208 || type == 0x209)
        if (PlayerManager* manager = PlayerManager::instance())
            if (Player* player = manager->player(0))
                player->drcLevelSet(type == 0x209 ? 2 : std::clamp(player->drcLevel + 1, 0, 5));
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    i32 free = -1;
    for (size_t i = 0; i < m_InventoryItems.size(); i++) {
        if (m_InventoryItems[i].type == type) return i32(i);
        if (free == -1 && m_InventoryItems[i].type == -1) free = i32(i);
    }

    OBJ* prefab = itemTemplate(type);
    if (!prefab) return -1;
    OBJ* copy = ai.OBJ_Duplicate(prefab);
    OBJRef* ref = copy ? ai.OBJ_ObjRefGet(copy) : nullptr;
    if (free != -1) {
        m_InventoryItems[size_t(free)] = {type, ref};
        return free;
    }

    m_InventoryItems.push_back({type, ref});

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
        if (-1 < m_InventoryItems[i].type && m_InventoryItems[i].type < 0x57) return i32(i);
    return -1;
}

OBJ* Inventory::itemObject(i32 index) const {
    if (index < 0 || size_t(index) >= m_InventoryItems.size() || !m_InventoryItems[size_t(index)].item) return nullptr;
    return g_AIFunctionTable->SCR_ObjRefResolve(m_InventoryItems[size_t(index)].item);
}

Weapon_Entity* Inventory::weaponOf(i32 index) const {
    // The selection's chain (0x100E6BE0): the pickup's PickableObject (0x100D9000), its item
    // instance (0x10169600), its Weapon_Entity (0x100D9140)
    OBJ* o = itemObject(index);
    PickableObject* p = o ? instanceOf<PickableObject>(o) : nullptr;
    OBJ* item = p ? p->itemInstance() : nullptr;

    return item ? instanceOf<Weapon_Entity>(item) : nullptr;
}

i32 Inventory::nextMelee() const {
    // 0x1024A3E0 (the game flags' bit 6, 0x101F71C0: [I] 0)
    if (!app_) return -1;
    const i32 t = app_->nextMelee();
    return t == -1 ? -1 : indexOf(t);
}

i32 Inventory::previousGun() const {
    // 0x1024A4C0
    if (!app_) return -1;
    const i32 t = app_->previousGun();
    return t == -1 ? -1 : indexOf(t);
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

bool Inventory::transfer(i32 n) {
    // 0x1024A630: the equipped slot's type's ammunition (0x10053510), 100..111 only
    if (!app_) return false;
    const i32 slot = app_->equipped();
    const i32 type = slot == -1 ? -1 : app_->slot(slot).type;
    const i32 ammo = Weapon_Entity::ammunitionOf(type);  // 0x10053510

    if (u32(ammo - 100) >= 0xC) return false;
    app_->transfer(ammo, n);
    if (app_->countOf(ammo) < 1) forget(ammo);
    return true;
}

void Inventory::forget(i32 type) {
    // 0x1024A6C0
    if (type == -1) return;
    for (Item& i : m_InventoryItems)
        if (i.type == type) {
            i.type = -1;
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

}  // namespace rabbids
