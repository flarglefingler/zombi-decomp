#pragma once

#include <array>
#include <string>
#include <vector>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Rabbids/Reflection/Reflection.h"

// RessourcesManager (header). Was: ressources_manager.h (moved only, not folded with another file); the
// implementation is RessourcesManager.cpp. docs/gameplay/loot.md 8.

// rabbids::RessourcesManager (hash 0xECB09E84, size 0x130, registration 0x102C5270, constructor
// 0x102C2A70, vtable 0x1034BEA0; base rabbids::AIMng; Mng_Ressources.obj in _kit_interne, the AI
// manager's +0x9C, set by its reset): the resources put on the maps. Once the player's inventory
// exists it deals (0x102C3F60, 0x102C3EB0):
//   - the lost weapons: each gun the player has seen that's neither in the inventory, nor in the
//     Safe House chest's record, nor on the previous survivor's zombie of this map (but the L9A1,
//     the bat and 10), each to a random area the macro map has visited;
//   - the local items: for each map of m_local_qty_range, a count between its bounds shared over
//     the four categories by m_global_cat_distribution, each category's share over the types the
//     player has seen by their percents, each item to a random area of the map (an ammunition's
//     quantity from m_AmmoQuantity_Curve over its capacity);
// keeps them in the profile (ressourceDistribution), and on each map hands them to the
// RessourceSpawners of its areas (0x102C3410): a weapon to a weapon spawner of its area, the items
// to the area's spawners shuffled. A resource picked up leaves the lists (0x102C4D80); a CCTV hub
// analysed marks its area scanned (HUBStatus). On a death (and Exec_RessourcesManager_Reroll) it
// deals again and shows the CCTV log. docs/gameplay/loot.md 8.
namespace Rabbids {

class HUB_CCTV;
class RessourceSpawner;

class RessourcesManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::RessourcesManager";

    // rabbids::RessourcesManager::ress_global_entry (0x10)
    struct GlobalEntry {
        std::string name;  // +0 name
        i32 percent = 0;   // +4 percent
        u32 qty = 0;       // +8 qty: the current deal's count
        i32 type = -1;     // +0xC itemType
    };

    // rabbids::RessourcesManager::HUB_Maps_Binding (0x10)
    struct Binding {
        i32 area = 0;          // +0 m_area (a macro map level)
        i32 mapId = 0;         // +4 m_mapId
        bool scanned = false;  // +0xC hasBeenScanned
    };

    // A lost weapon (0xC): its type, +4 never written (the stack's), its area
    struct Weapon {
        i32 type = -1;
        i32 mapId = 0;  // [I] the stack's word in the DLL; 0 here (docs/deviations.md T161)
        i32 area = 0;
    };

    // A local item (0x10): {qty, type, mapId, area}, rabbids_save::Ressource's layout
    struct Item {
        i32 qty = 0;
        i32 type = -1;
        i32 mapId = 0;
        i32 area = 0;
    };

    // A registered spawner (0xC): the spawner, its hub's map and area
    struct Spawner {
        RessourceSpawner* spawner = nullptr;
        i32 mapId = 0;
        i32 area = 0;
    };

    explicit RessourcesManager(const reflx::View& values);

    // 0x102C2E00: the AI manager's +0x9C cleared
    ~RessourcesManager() override;

    // The AI manager's +0x9C (0x10169670), null without
    static RessourcesManager* instance();

    // Exec_RessourcesManager_Reroll (0x102C2A40 -> 0x102C3090) {displayHUDMessage}
    static void methodsRegister();

    // vt+0x10 (0x102C4CF0): the object's apply rank 0xF, the spawners, the +0xE0 list and the hubs
    // emptied, delivered (+0xC9) cleared, the map (+0x11C) −1, the AI manager's +0x9C this; the lists
    // restored from the profile (the save manager's 0x101BE570 -> 0x102C4F70)
    void reset() override;

    // vt+0x14 (0x102C31A0): delivered (+0xC9) cleared
    void init() override;

    // vt+0x1C (0x102C31B0): a new map (the game flow's +0xA8): the scanned areas from the profile
    // (0x101BE5A0); with the game manager and its menus clear (0x10288C10): after a death (+0x128)
    // nothing until a map change with the flow's +0xDC 2; else the delay (+0x120) counted down,
    // then the CCTV log (+0x124: displayCCTVLogEvent with the menu bank's text 0x82 while above 0,
    // hidden at 0); with the player's inventory: dealt (+0xC8) and not delivered on this map with
    // spawners and hubs listed, delivered (0x102C3410); not dealt, dealt (0x102C3F60, 0x102C3EB0)
    // and the profile's list written (0x101C0100)
    void update(f32 dt) override;

    // 0x102C4C20: a spawner listed with its hub's map (+0x30) and area (+0x38) when its hub is
    // listed ([I] the DLL leaves the stack's words otherwise, docs/deviations.md T161: 0)
    void spawnerRegister(RessourceSpawner* spawner);

    // 0x102C4B70: a hub listed; the spawners that name it given its map and area
    void hubRegister(HUB_CCTV* hub);

    // 0x102C5DB0: the binding of `area` scanned; the profile's scanned areas written (0x101C0130)
    void areaScanned(i32 area);

    // 0x102C4D80(type, count): a resource taken on the macro map's current place (+0x7B0): a gun
    // (1..0x55) out of the weapons, another out of the items when its count matches
    void taken(i32 type, i32 count);

    // 0x102C3140(delay, log, wait): dealt again (0x102C3F60, 0x102C3EB0, 0x101C0100), the CCTV log's
    // delay (+0x120) and time (+0x124), the wait for the next map (+0x128): the death's
    // (0x101A03E0: 4, 2, 1)
    void death(f32 delay, f32 log, bool wait);

    // 0x102C4420: how many bindings are scanned (+1 each), and their count less one
    void scannedCount(u8* lastIndex, u8* scannedTotal) const;

    // The profile's parts (the save manager's +0xD90 and +0xDA4)
    // 0x102C5C90: the weapons as {1, type, +4, area}, then the items
    std::vector<Item> capture() const;

    // 0x102C4F70: the lists from the profile's (a type 0 or above 0x55 an item, else a weapon),
    // dealt (+0xC8) when any; each sorted by its map (0x102C22E0, 0x102C21E0: Visual C++'s sort)
    void restore(const std::vector<Item>& saved);

    // 0x102C5C10: the scanned bindings' areas
    std::vector<i32> scannedCapture() const;

    // 0x102C4EF0: the bindings of these areas scanned
    void scannedRestore(const std::vector<i32>& areas);

    struct WeaponMap {
        i32 mapId = 0;
        i32 type = -1;
        i32 area = 0;
    };

    // 0x10225E70: the CCTV uses the area's undiscovered placed weapons if there are no rerolled guns.
    const std::vector<WeaponMap>& placedWeapons() const { return m_weapon_by_map; }

    // Tools: the lists
    bool dealt() const { return dealt_; }
    const std::vector<Weapon>& weapons() const { return weapons_; }
    const std::vector<Item>& items() const { return items_; }
    const std::vector<Binding>& bindings() const { return m_HUB_Maps_Binding; }

private:
    // 0x102C3F60: the lost weapons, false without the Safe House chest (0x51113D51) or the macro map
    bool lostWeaponsDeal();

    // 0x102C3EB0: the local items of every map of m_local_qty_range (MTH_IntRand between its bounds)
    bool localDeal();

    // 0x102C4E60: the four categories' counts 0
    void countsClear();

    // 0x102C3740: `count` items shared: a category's floor(its percent × count × 0.01 + 0.5) one at a
    // time, each to the seen type the random table's percent falls on, going round the seen types
    void share(u32 count);

    // 0x102C4480: category `category`'s counts into the items of map `mapId`, each to a random area
    // of it
    void categoryItems(i32 category, i32 mapId);

    // 0x102C3410: the map's resources to its areas' spawners
    void deliver(i32 mapId);

    // 0x102C49E0: the spawners of `area` (only the weapons' with `weapons`); whether one is a loot
    // container (+0x54 1)
    void areaSpawners(i32 area, bool* container, std::vector<Spawner>& out, bool weapons) const;

    // 0x102C4310: the bindings' areas of `mapId`
    std::vector<i32> mapAreas(i32 mapId) const;

    // 0x102C4AB0: the Safe House chest's record (map 1, key 0x51113D51, 0x101C0E70) holds `type`
    static bool chestHolds(i32 type);

    // The reflected fields
    std::array<u32, 4> m_global_cat_distribution{};                 // +0x30 m_global_cat_distribution
    std::array<std::vector<GlobalEntry>, 4> m_global_distribution;  // +0x40 m_global_distribution
    std::vector<WeaponMap> m_weapon_by_map;                         // +0x80 m_weapon_by_map
    std::vector<Binding> m_HUB_Maps_Binding;                        // +0x90 m_HUB_Maps_Binding
    MathCurve* m_AmmoQuantity_Curve = nullptr;                      // +0xA0 m_AmmoQuantity_Curve
    f32 m_timeToDisplayCCTV_Log = 0;                                // +0xA8 m_timeToDisplayCCTV_Log

    struct LocalSetup {
        i32 mapId = 0;
        i32 qtyMin = 0;
        i32 qtyMax = 0;
    };

    std::vector<LocalSetup> m_local_qty_range;  // +0xAC m_local_qty_range
    bool m_debug_mode = false;                  // +0xBC m_debug_mode
    i32 m_debug_localMap = 0;                   // +0xC0 m_debug_localMap

    // The state
    bool dealt_ = false;             // +0xC8
    bool delivered_ = false;         // +0xC9
    std::vector<Spawner> spawners_;  // +0xD0
    std::vector<HUB_CCTV*> hubs_;    // +0xF0
    std::vector<Weapon> weapons_;    // +0xFC
    std::vector<Item> items_;        // +0x10C
    i32 map_ = -1;                   // +0x11C
    f32 delay_ = -1.0f;              // +0x120
    f32 logTime_ = -1.0f;            // +0x124
    bool waitMap_ = false;           // +0x128
};

}  // namespace Rabbids
