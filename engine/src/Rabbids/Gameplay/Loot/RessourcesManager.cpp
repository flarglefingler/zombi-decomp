// rabbids::RessourcesManager (hash 0xECB09E84, registration 0x102C5270, constructor 0x102C2A70): the
// resources put on the maps. Once the player's inventory exists it deals the lost weapons (0x102C3F60)
// and the local items (0x102C3EB0), hands them to the RessourceSpawners of each area (0x102C3410),
// takes a resource off its list when it is picked up (0x102C4D80) and keeps the lists and the scanned
// areas for the profile. It is the AI manager's +0x9C (no AI table slot of its own); its one method is
// Exec_RessourcesManager_Reroll.
// Was: ressources_manager.h / ressources_manager.cpp (moved only, not folded with another file).
// docs/gameplay/loot.md 8.
#include "Rabbids/Gameplay/Loot/RessourcesManager.h"

#include "Rabbids/Coop/CoopLink.h"

#include <cmath>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Math/Vector.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/APPMacroMap.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Menus/MainMenu/MenuControls.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Gameplay/Loot/LootSpawners.h"
#include "Rabbids/Gameplay/Loot/AI_InteractiveObjectCallback.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/Managers/AIManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/Trigger.h"

namespace Rabbids {

namespace {

constexpr u32 kChest = 0x51113D51;  // the Safe House's chest (map 1)
constexpr i32 kMacroMapApp = 24;    // the DRC manager's +0x2F4 (0x102AAE70): the macro map

// The apply rank reset() gives the manager's object (0x102C4CF0, OBJ_ApplyRankSet(object, 0xF)).
constexpr i32 kObjectApplyRank = 0xF;

// The menu bank's text 0x82 shown by the CCTV log while its time is above 0 (the player manager's
// +0x1000, file 5, 0x100061D0).
constexpr i32 kCctvLogMenuText = 0x82;

// The weapon types are 1..0x55 (0x102C4D80: u32(type - 1) < 0x55; 0x102C4F70: a type 0 or above 0x55
// is an item).
constexpr u32 kLastWeaponType = 0x55;

// The weapons the player may have seen, 1..0x16 (0x1019A090).
constexpr i32 kSeenWeaponLimit = 0x17;

// The four item categories: ammunition, throwing, medipack, traps.
constexpr size_t kCategoryCount = 4;

// The DLL's loops over the lists stop at 0x100 entries, and the zombie's inventory count is read as
// its low byte.
// [I] untraced: the exact loop counter's width (the lists never get this long in the data).
constexpr u32 kLoopCap = 0x100;
constexpr u32 kByteMask = 0xFF;

// The game flow's mode (+0xDC) after a death: the wait for a map change ends on it (0x102C31B0).
constexpr i32 kGameFlowModeAfterDeath = 2;

// The reroll's CCTV log time with the message (Exec_RessourcesManager_Reroll, 0x102C3090), seconds.
constexpr f32 kRerollLogSeconds = 6.0f;

// The records of ZOMBI --headless --ressources (FlowEvent::kRessource's `a`, docs/gameplay/loot.md 8).
// [I] Ours (tools only): the DLL has no such log.
constexpr i32 kLogDealt = 1;              // dealt: b lost weapons, c items
constexpr i32 kLogDealtWithoutChest = 2;  // dealt without the chest
constexpr i32 kLogTaken = 3;              // one of type b (count c) taken off the lists
constexpr i32 kLogAreaScanned = 4;        // area b scanned
constexpr i32 kLogWeaponGiven = 5;        // the object's spawner given a weapon of type b
constexpr i32 kLogItemGiven = 6;          // the object's spawner given c of type b

Player* gamePlayer() {
    PlayerManager* playerManager = PlayerManager::instance();
    return playerManager ? playerManager->player(0) : nullptr;
}

APPMacroMap* macroMap() {
    const DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<APPMacroMap*>(drc->applicationAt(kMacroMapApp)) : nullptr;
}

SaveManager* saves() {
    Universe* universe = Universe::instance();
    return universe ? &universe->saves() : nullptr;
}

// Tools only (ZOMBI --headless --ressources): a record
void ressourceLog(i32 first, i32 second, i32 third, OBJ* object = nullptr) {
    FlowEvent event;
    event.kind = FlowEvent::kRessource;
    event.a = first;
    event.b = second;
    event.c = third;
    event.object = object;
    flowLogAdd(event);
}

i32 reroll(ai::Model* instance, const reflx::MethodParams* methodArgs) {
    // Exec_RessourcesManager_Reroll (0x102C2A40 -> 0x102C3090) {rerollParam: displayHUDMessage +0}:
    // with its parameters, dealt again, the CCTV log at once for 6 s with the message, else none (0,
    // hidden at once), no delay, no wait; 1
    auto* manager = dynamic_cast<RessourcesManager*>(instance);
    const reflx::View* params = methodParams(methodArgs);
    if (!manager || !params) return 1;

    const bool message = params->boolField("displayHUDMessage").value_or(false);
    manager->death(0.0f, message ? kRerollLogSeconds : 0.0f, false);

    return 1;
}

reflx::Method g_methods[] = {
    {"Exec_RessourcesManager_Reroll", 0, 0, &reroll},
};

}  // namespace

RessourcesManager::RessourcesManager(const reflx::View& values) {
    // 0x102C2A70 (the lists empty, +0xC8 / +0xC9 0, +0x120 / +0x124 −1) and 0x102C5270's fields
    const reflx::View categories = values.structField("m_global_cat_distribution");
    m_global_cat_distribution = {
        categories.u32Field("m_cat_ammo").value_or(0), categories.u32Field("m_cat_throwing").value_or(0),
        categories.u32Field("m_cat_medipack").value_or(0), categories.u32Field("m_cat_traps").value_or(0)};

    const reflx::View distribution = values.structField("m_global_distribution");
    static constexpr const char* kLists[kCategoryCount] = {"m_ammo", "m_throwing", "m_medipack", "m_traps"};
    for (size_t category = 0; category < kCategoryCount; category++) {
        for (size_t i = 0, count = distribution.arraySize(kLists[category]); i < count; i++) {
            const reflx::View entry = distribution.element(kLists[category], i);
            m_global_distribution[category].push_back(
                {entry.stringField("name").value_or(""), entry.i32Field("percent").value_or(0),
                 entry.u32Field("qty").value_or(0), entry.i32Field("itemType").value_or(-1)});
        }
    }

    for (size_t i = 0, count = values.arraySize("m_weapon_by_map"); i < count; i++) {
        const reflx::View entry = values.element("m_weapon_by_map", i);
        m_weapon_by_map.push_back({entry.structField("mapId").i32Field("m_value").value_or(0),
                                   entry.i32Field("itemType").value_or(-1), entry.i32Field("area").value_or(0)});
    }

    for (size_t i = 0, count = values.arraySize("m_HUB_Maps_Binding"); i < count; i++) {
        const reflx::View entry = values.element("m_HUB_Maps_Binding", i);
        m_HUB_Maps_Binding.push_back({entry.i32Field("m_area").value_or(0),
                                      entry.structField("m_mapId").i32Field("m_value").value_or(0),
                                      entry.boolField("hasBeenScanned").value_or(false)});
    }

    m_AmmoQuantity_Curve = curveGet(values.keyField("m_AmmoQuantity_Curve").value_or(0));
    m_timeToDisplayCCTV_Log = values.f32Field("m_timeToDisplayCCTV_Log").value_or(0);
    for (size_t i = 0, count = values.arraySize("m_local_qty_range"); i < count; i++) {
        const reflx::View entry = values.element("m_local_qty_range", i);
        m_local_qty_range.push_back({entry.structField("mapId").i32Field("m_value").value_or(0),
                                     entry.i32Field("qty_min").value_or(0), entry.i32Field("qty_max").value_or(0)});
    }

    m_debug_mode = values.boolField("m_debug_mode").value_or(false);
    m_debug_localMap = values.structField("m_debug_localMap").i32Field("m_value").value_or(0);
}

RessourcesManager::~RessourcesManager() {
    // 0x102C2E00
    if (AIManager* aiManager = AIManager::instance()) aiManager->ressourcesSet(nullptr);
}

RessourcesManager* RessourcesManager::instance() {
    // 0x10169670
    const AIManager* aiManager = AIManager::instance();
    return aiManager ? aiManager->ressources() : nullptr;
}

void RessourcesManager::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

void RessourcesManager::reset() {
    // 0x102C4CF0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, kObjectApplyRank);
    spawners_.clear();
    hubs_.clear();
    delivered_ = false;
    map_ = -1;
    if (AIManager* aiManager = AIManager::instance()) aiManager->ressourcesSet(this);
    if (SaveManager* saveManager = saves()) saveManager->ressourcesRestore();  // 0x101BE570 -> 0x102C4F70
}

void RessourcesManager::init() {
    // 0x102C31A0
    delivered_ = false;
}

void RessourcesManager::update(f32 dt) {
    // 0x102C31B0
    Universe* universe = Universe::instance();
    bool mapChanged = false;
    if (universe && universe->gameFlow().mapId() != map_) {
        map_ = universe->gameFlow().mapId();
        if (SaveManager* saveManager = saves()) saveManager->scannedHubsRestore();  // 0x101BE5A0 -> 0x102C4EF0
        mapChanged = true;
    }

    Player* player = gamePlayer();
    const GameManager* game = GameManager::instance();
    if (game && game->hudGaugesShown()) {  // 0x10288C10
        if (waitMap_) {
            if (!universe || universe->gameFlow().mode() != kGameFlowModeAfterDeath || !mapChanged) return;
            waitMap_ = false;
            return;
        }

        if (0.0f < delay_) {
            delay_ = delay_ - g_AIFunctionTable->MTH_FloatMin(dt, delay_);  // ABI 759
        } else {
            if (!player) return;

            if (0.0f < logTime_) {
                logTime_ = logTime_ - g_AIFunctionTable->MTH_FloatMin(dt, logTime_);

                // The menu bank's text 0x82 (the player manager's +0x1000, file 5, 0x100061D0)
                if (Hud* hud = gameHud()) hud->cctvLogShow(true, menuText(kCctvLogMenuText));  // 0x100241F0, 0x1012E9A0
            } else if (logTime_ == 0.0f) {
                if (Hud* hud = gameHud()) hud->cctvLogShow(false, "");
                logTime_ = -1.0f;
            }
        }
    }

    PlayableActor* actor = player ? player->actor : nullptr;
    if (!actor || !actor->inventory()) return;

    // Ours (co-op, coop.md 12.28): a guest deals and delivers nothing; the host's pickups are made on it (CoopLink)
    if (CoopLink::guest()) return;

    if (dealt_) {
        if (!delivered_ && !spawners_.empty() && !hubs_.empty()) {
            deliver(map_);  // 0x102C3410
            delivered_ = true;
        }

        if (dealt_) return;
    }

    // (each frame until the lost weapons' deal finds the Safe House chest)
    dealt_ = lostWeaponsDeal();  // 0x102C3F60
    dealt_ = localDeal() && dealt_;  // 0x102C3EB0 (AND)
    if (SaveManager* saveManager = saves()) saveManager->ressourcesCapture();  // 0x101C0100
    if (dealt_) ressourceLog(kLogDealt, i32(weapons_.size()), i32(items_.size()));
}

void RessourcesManager::spawnerRegister(RessourceSpawner* spawner) {
    // 0x102C4C20
    if (!spawner) return;

    Spawner entry;
    entry.spawner = spawner;
    const HUB_CCTV* spawnerHub = spawner->hubInstance();  // 0x10238F60
    for (const HUB_CCTV* hub : hubs_) {
        if (spawnerHub == hub) {
            entry.mapId = hub->mapId();  // +0x30
            entry.area = hub->area();  // +0x38
        }
    }

    spawners_.push_back(entry);
}

void RessourcesManager::hubRegister(HUB_CCTV* hub) {
    // 0x102C4B70: the spawners whose hub's object is this one's
    for (Spawner& entry : spawners_) {
        const HUB_CCTV* spawnerHub = entry.spawner ? entry.spawner->hubInstance() : nullptr;
        if (spawnerHub && spawnerHub->object == hub->object) {
            entry.mapId = hub->mapId();
            entry.area = hub->area();
        }
    }

    hubs_.push_back(hub);
}

void RessourcesManager::areaScanned(i32 area) {
    // 0x102C5DB0: the first binding of the area
    for (Binding& binding : m_HUB_Maps_Binding) {
        if (binding.area == area) {
            binding.scanned = true;
            break;
        }
    }

    ressourceLog(kLogAreaScanned, area, 0);
    if (SaveManager* saveManager = saves()) saveManager->scannedHubsCapture();  // 0x101C0130
}

void RessourcesManager::taken(i32 type, i32 count) {
    // 0x102C4D80: on the macro map's current place (+0x7B0)
    const APPMacroMap* macroMapApp = macroMap();
    if (!macroMapApp) return;

    const i32 place = macroMapApp->currentPlace();
    if (u32(type - 1) < kLastWeaponType) {
        for (auto it = weapons_.begin(); it != weapons_.end(); ++it) {
            if (it->type == type && it->area == place) {
                weapons_.erase(it);  // 0x102C4290
                ressourceLog(kLogTaken, type, count);
                return;
            }
        }

        return;
    }

    for (auto it = items_.begin(); it != items_.end(); ++it) {
        if (it->type == type && it->area == place && it->qty == count) {
            items_.erase(it);
            ressourceLog(kLogTaken, type, count);
            return;
        }
    }
}

void RessourcesManager::death(f32 delay, f32 log, bool wait) {
    // 0x102C3140 (and 0x102C3090, the reroll, with (0, 6 or 0, 0))
    dealt_ = lostWeaponsDeal();
    dealt_ = localDeal() && dealt_;
    if (SaveManager* saveManager = saves()) saveManager->ressourcesCapture();  // 0x101C0100
    ressourceLog(dealt_ ? kLogDealt : kLogDealtWithoutChest, i32(weapons_.size()), i32(items_.size()));
    delay_ = delay;  // +0x120
    logTime_ = log;  // +0x124
    waitMap_ = wait;  // +0x128
}

void RessourcesManager::scannedCount(u8* lastIndex, u8* scannedTotal) const {
    // 0x102C4420
    for (const Binding& binding : m_HUB_Maps_Binding) {
        if (binding.scanned) *scannedTotal = u8(*scannedTotal + 1);
    }

    *lastIndex = u8(u8(m_HUB_Maps_Binding.size()) - 1);
}

bool RessourcesManager::chestHolds(i32 type) {
    // 0x102C4AB0 -> 0x101C0E70(1, the chest, out)
    const SaveManager* saveManager = saves();
    const std::vector<SaveManager::LootItem>* lootItems = saveManager ? saveManager->lootReadMap(1, kChest) : nullptr;
    if (!lootItems) return false;

    for (const SaveManager::LootItem& lootItem : *lootItems) {
        if (lootItem.type == type) return true;
    }

    return false;
}

bool RessourcesManager::lostWeaponsDeal() {
    // 0x102C3F60
    weapons_.clear();
    APPMacroMap* macroMapApp = macroMap();  // 0x102AAE70
    if (!macroMapApp) return false;

    // The chest's object of the world (the engine interface's vt+0x18 by its key: [I] taken as
    // OBJ_IsLoaded, the world's object of a key) and its loot container
    OBJ* chest = g_AIFunctionTable->OBJ_IsLoaded(kChest);
    if (!chest || !instanceOf<AI_InteractiveObjectCallback>(chest)) return false;  // 0x10093150

    Player* player = gamePlayer();
    std::vector<i32> seen;
    Inventory* inventory = nullptr;

    if (player) {
        // 0x1019A090: the weapons 1..0x16 seen
        for (i32 type = 1; type < kSeenWeaponLimit; type++) {
            if (player->itemIsSeen(type)) seen.push_back(type);
        }

        inventory = player->actor ? player->actor->inventory() : nullptr;
    }

    for (const i32 type : seen) {
        if (chestHolds(type) || type == 1 || type == 10 || type == 6 || !inventory) continue;
        if (inventory->countInRange(type, type) != 0) continue;  // 0x1024A3A0(t, t)

        // On the previous survivor's zombie of this map (0x101BCD00: its items, +0x18 / +0x1C)
        bool onZombie = false;
        const SaveManager* saveManager = saves();
        if (saveManager && Universe::instance()) {
            const SaveManager::LastZombie* zombie =
                saveManager->lastZombieForMap(Universe::instance()->gameFlow().mapId());
            if (zombie) {
                for (size_t i = 0; i < (zombie->inventory.size() & kByteMask); i++) {  // (its count's byte)
                    if (zombie->inventory[i].type == type) onZombie = true;
                }
            }
        }

        if (onZombie) continue;

        weapons_.push_back({type, 0, 0});  // 0x1026B9C0
    }

    randomShuffle(weapons_.begin(), weapons_.end());  // 0x102C2180 (rand())

    // Each a random area of the visited macro map levels (0x10214990), MTH_IntRand(0, their count)
    std::vector<i32> areas;
    for (const Binding& binding : m_HUB_Maps_Binding) {
        if (macroMapApp->visited(binding.area)) areas.push_back(binding.area);
    }

    for (Weapon& weapon : weapons_) {
        const i64 areaIndex = g_AIFunctionTable->MTH_IntRand(0, i64(areas.size()));

        // [I] none visited reads past the list in the DLL
        weapon.area = areas.empty() ? 0 : areas[size_t(areaIndex)];
    }

    return true;
}

void RessourcesManager::countsClear() {
    // 0x102C4E60
    for (auto& list : m_global_distribution) {
        for (GlobalEntry& entry : list) entry.qty = 0;
    }
}

bool RessourcesManager::localDeal() {
    // 0x102C3EB0
    items_.clear();
    for (const LocalSetup& setup : m_local_qty_range) {
        countsClear();

        const i64 count = g_AIFunctionTable->MTH_IntRand(setup.qtyMin, setup.qtyMax);
        share(u32(count));  // 0x102C3740

        for (size_t category = 0; category < kCategoryCount; category++) {
            categoryItems(i32(category), setup.mapId);  // 0x102C4480
        }
    }

    return true;
}

void RessourcesManager::share(u32 count) {
    // 0x102C3740, each category in turn: the seen types' entries, then n = floorf((float)(u32)(percent
    // × q) × 0.01 + 0.5) (the SSE floor), one item at a time while n > 0: p = (int)(the random table's
    // value × 100), the entries' percents taken off p going round from the first seen until p <= 0,
    // the last one taken (the entry 0 when p starts at 0 or below) given one
    const Player* player = gamePlayer();
    for (size_t category = 0; category < kCategoryCount; category++) {
        std::vector<GlobalEntry>& list = m_global_distribution[category];
        std::vector<u32> seenEntries;  // the indices of the entries whose type the player has seen
        for (u32 i = 0; i < list.size() && i < kLoopCap; i++) {
            if (player && player->itemIsSeen(list[i].type)) seenEntries.push_back(i);  // 0x1019A210
        }

        const u32 product = m_global_cat_distribution[category] * count;
        const f32 scaled = f32(f64(product)) * 0.01f + 0.5f;
        f32 remaining = std::floor(scaled);
        while (0.0f < remaining) {
            if (seenEntries.empty()) break;

            const f32 roll = g_zd_RandomTable.next() * 100.0f;
            i32 percentLeft = i32(roll);  // FISTP, the truncation
            u32 last = 0;
            u32 cursor = 0;
            while (0 < percentLeft) {
                last = seenEntries[cursor];
                percentLeft -= list[last].percent;
                cursor = (cursor + 1) % u32(seenEntries.size());
            }

            list[last].qty++;
            remaining = remaining - 1.0f;
        }
    }
}

void RessourcesManager::categoryItems(i32 category, i32 mapId) {
    // 0x102C4480: each entry's count, one item each: the ammunition's (category 0) quantity the type's
    // m_Pickable_CapacityMax (0x102CB3E0) as a float times the curve at the random table's value,
    // times 0.01 (mulss), truncated (FISTP with the rounding control 0xC00), at most that capacity
    // and at least 1; the others' 1; a random area of the map (0x102C4310, MTH_IntRand(0, their
    // count)). [I] A map without areas (1 and 8 of m_local_qty_range) leaves the area word on the
    // stack as it was: the item before's in the call, 0 at first (docs/deviations.md T161)
    std::vector<GlobalEntry>& list = m_global_distribution[size_t(category)];
    i32 area = 0;
    for (u32 i = 0; i < list.size() && i < kLoopCap; i++) {
        for (u32 k = 0; k < list[i].qty && k < kLoopCap; k++) {
            Item item;
            item.type = list[i].type;
            item.mapId = mapId;

            if (category == 0) {
                i32 capacity = 0;
                if (Player* player = gamePlayer(); player && player->actor && player->actor->inventory()) {
                    i32 heldCount = 0;
                    if (!player->actor->inventory()->templatePickable(item.type, &heldCount, &capacity, nullptr,
                                                                      nullptr))
                        capacity = 0;
                }

                const f32 curveValue = g_AIFunctionTable->MTH_FloatCurve(m_AmmoQuantity_Curve, g_zd_RandomTable.next());
                const f32 quantity = curveValue * f32(f64(u32(capacity))) * 0.01f;
                const i32 truncated = i32(i64(quantity));  // FISTP qword, the low word

                item.qty = capacity;
                if (truncated <= capacity) item.qty = truncated < 1 ? 1 : truncated;
            } else {
                item.qty = 1;
            }

            const std::vector<i32> areas = mapAreas(mapId);
            if (!areas.empty()) area = areas[size_t(g_AIFunctionTable->MTH_IntRand(0, i64(areas.size())))];
            item.area = area;
            items_.push_back(item);
        }
    }
}

std::vector<i32> RessourcesManager::mapAreas(i32 mapId) const {
    // 0x102C4310
    std::vector<i32> out;
    for (const Binding& binding : m_HUB_Maps_Binding) {
        if (binding.mapId == mapId) out.push_back(binding.area);
    }

    return out;
}

void RessourcesManager::areaSpawners(i32 area, bool* container, std::vector<Spawner>& out, bool weapons) const {
    // 0x102C49E0
    *container = false;
    for (const Spawner& entry : spawners_) {
        if (entry.area != area) continue;
        if (entry.spawner && entry.spawner->flag54() == 1) *container = true;
        if (!weapons || (entry.spawner && entry.spawner->weaponAllowed())) out.push_back(entry);
    }
}

void RessourcesManager::deliver(i32 mapId) {
    // 0x102C3410
    const std::vector<i32> areas = mapAreas(mapId);
    bool container = false;
    u8 next = 0;  // ebp−2: the spawner to try next, kept from area to area
    u8 misses = 0;  // bl: the spawners found full since the last success
    std::vector<Spawner> candidates;

    // The weapons: each to a weapon spawner of its area at the generator's draw, the area's weapon
    // spawners emptied first (vt+0x68)
    for (u32 areaIndex = 0; areaIndex < areas.size() && areaIndex < kLoopCap; areaIndex++) {
        candidates.clear();
        areaSpawners(areas[areaIndex], &container, candidates, true);
        if (candidates.empty()) continue;

        for (Spawner& candidate : candidates) candidate.spawner->emptied();

        for (u32 weaponIndex = 0; weaponIndex < weapons_.size() && weaponIndex < kLoopCap; weaponIndex++) {
            if (weapons_[weaponIndex].area != areas[areaIndex]) continue;

            const i32 spawnerCount = i32(candidates.size());
            const i32 pick = i32(g_zd_Random.step()) % (spawnerCount < 0 ? -spawnerCount : spawnerCount);
            candidates[size_t(pick)].spawner->add(weapons_[weaponIndex].type, 1);  // vt+0x54
            ressourceLog(kLogWeaponGiven, weapons_[weaponIndex].type, 1, candidates[size_t(pick)].spawner->object);
        }
    }

    // The items: the area's spawners shuffled (rand()), each item of the area (the items being sorted
    // by map, the first of a later map ends the area) to the next spawner not full, going round
    for (u32 areaIndex = 0; areaIndex < areas.size() && areaIndex < kLoopCap; areaIndex++) {
        candidates.clear();
        areaSpawners(areas[areaIndex], &container, candidates, false);
        randomShuffle(candidates.begin(), candidates.end());  // 0x102C2180

        const u32 spawnerCount = u32(candidates.size());
        for (size_t itemIndex = 0; itemIndex < items_.size(); itemIndex++) {
            const Item& item = items_[itemIndex];
            if (item.area != areas[areaIndex]) continue;
            if (mapId < item.mapId) break;

            bool placed = false;
            while (!placed) {
                if (u32(misses) == spawnerCount && !container) break;
                if (spawnerCount <= u32(next)) break;

                RessourceSpawner* spawner = candidates[next].spawner;
                if (!spawner || spawner->full()) {  // vt+0x64
                    misses = u8(misses + 1);
                } else {
                    spawner->add(item.type, item.qty);  // vt+0x54
                    spawner->typeGiven(item.type);  // +0x3C
                    ressourceLog(kLogItemGiven, item.type, item.qty, spawner->object);
                    placed = true;
                    misses = 0;
                }

                next = u8((u32(next) + 1) % spawnerCount);
            }
        }
    }
}

std::vector<RessourcesManager::Item> RessourcesManager::capture() const {
    // 0x102C5C90
    std::vector<Item> out;
    for (const Weapon& weapon : weapons_) out.push_back({1, weapon.type, weapon.mapId, weapon.area});
    for (const Item& item : items_) out.push_back(item);

    return out;
}

void RessourcesManager::restore(const std::vector<Item>& saved) {
    // 0x102C4F70
    weapons_.clear();
    items_.clear();
    for (const Item& record : saved) {
        if (record.type == 0 || kLastWeaponType < u32(record.type))
            items_.push_back(record);
        else
            weapons_.push_back({record.type, record.mapId, record.area});

        dealt_ = true;
    }

    msvcSort(weapons_.begin(), weapons_.end(),
             [](const Weapon& left, const Weapon& right) { return left.mapId < right.mapId; });
    msvcSort(items_.begin(), items_.end(),
             [](const Item& left, const Item& right) { return left.mapId < right.mapId; });
}

std::vector<i32> RessourcesManager::scannedCapture() const {
    // 0x102C5C10
    std::vector<i32> out;
    for (const Binding& binding : m_HUB_Maps_Binding) {
        if (binding.scanned) out.push_back(binding.area);
    }

    return out;
}

void RessourcesManager::scannedRestore(const std::vector<i32>& areas) {
    // 0x102C4EF0
    for (const i32 area : areas) {
        for (Binding& binding : m_HUB_Maps_Binding) {
            if (binding.area == area) {
                binding.scanned = true;
                break;
            }
        }
    }
}

}  // namespace Rabbids
