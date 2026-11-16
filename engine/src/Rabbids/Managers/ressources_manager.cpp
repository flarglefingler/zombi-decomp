// rabbids::RessourcesManager: the resources put on the maps. docs/gameplay/loot.md 8.
#include "Rabbids/Managers/ressources_manager.h"

#include <cmath>

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Math/curves.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/UserInterface/Menus/MainMenu/menu_list.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Gameplay/Props/hub_cctv.h"
#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Props/ressource_spawner.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Library/msvc_algorithm.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/random.h"
#include "Rabbids/Triggers/methods.h"

namespace rabbids {

namespace {

constexpr u32 kChest = 0x51113D51;  // the Safe House's chest (map 1)
constexpr i32 kMacroMapApp = 24;    // the DRC manager's +0x2F4 (0x102AAE70): the macro map

Player* gamePlayer() {
    PlayerManager* pm = PlayerManager::instance();
    return pm ? pm->player(0) : nullptr;
}

APPMacroMap* macroMap() {
    const DRCManager* drc = DRCManager::instance();
    return drc ? dynamic_cast<APPMacroMap*>(drc->applicationAt(kMacroMapApp)) : nullptr;
}

SaveManager* saves() {
    Universe* u = Universe::instance();
    return u ? &u->saves() : nullptr;
}

// Tools only (ZOMBI --headless --ressources): a record
void ressourceLog(i32 a, i32 b, i32 c, OBJ* object = nullptr) {
    FlowEvent e;
    e.kind = FlowEvent::kRessource;
    e.a = a;
    e.b = b;
    e.c = c;
    e.object = object;
    flowLogAdd(e);
}

i32 reroll(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_RessourcesManager_Reroll (0x102C2A40 -> 0x102C3090) {rerollParam: displayHUDMessage +0}:
    // with its parameters, dealt again, the CCTV log at once for 6 s with the message, else none (0,
    // hidden at once), no delay, no wait; 1
    auto* m = dynamic_cast<RessourcesManager*>(instance);
    const reflx::View* v = methodParams(p);
    if (!m || !v) return 1;
    const bool message = v->boolField("displayHUDMessage").value_or(false);
    m->death(0.0f, message ? 6.0f : 0.0f, false);

    return 1;
}

reflx::Method g_methods[] = {
    {"Exec_RessourcesManager_Reroll", 0, 0, &reroll},
};

}  // namespace

RessourcesManager::RessourcesManager(const reflx::View& values) {
    // 0x102C2A70 (the lists empty, +0xC8 / +0xC9 0, +0x120 / +0x124 −1) and 0x102C5270's fields
    const reflx::View cat = values.structField("m_global_cat_distribution");
    m_global_cat_distribution = {cat.u32Field("m_cat_ammo").value_or(0), cat.u32Field("m_cat_throwing").value_or(0),
                                 cat.u32Field("m_cat_medipack").value_or(0), cat.u32Field("m_cat_traps").value_or(0)};
    const reflx::View dist = values.structField("m_global_distribution");
    static constexpr const char* kLists[4] = {"m_ammo", "m_throwing", "m_medipack", "m_traps"};
    for (size_t c = 0; c < 4; c++)
        for (size_t i = 0, n = dist.arraySize(kLists[c]); i < n; i++) {
            const reflx::View e = dist.element(kLists[c], i);
            m_global_distribution[c].push_back({e.stringField("name").value_or(""), e.i32Field("percent").value_or(0),
                                                e.u32Field("qty").value_or(0), e.i32Field("itemType").value_or(-1)});
        }
    for (size_t i = 0, n = values.arraySize("m_weapon_by_map"); i < n; i++) {
        const reflx::View e = values.element("m_weapon_by_map", i);
        m_weapon_by_map.push_back({e.structField("mapId").i32Field("m_value").value_or(0),
                                   e.i32Field("itemType").value_or(-1), e.i32Field("area").value_or(0)});
    }

    for (size_t i = 0, n = values.arraySize("m_HUB_Maps_Binding"); i < n; i++) {
        const reflx::View e = values.element("m_HUB_Maps_Binding", i);
        m_HUB_Maps_Binding.push_back({e.i32Field("m_area").value_or(0),
                                      e.structField("m_mapId").i32Field("m_value").value_or(0),
                                      e.boolField("hasBeenScanned").value_or(false)});
    }

    m_AmmoQuantity_Curve = curveGet(values.keyField("m_AmmoQuantity_Curve").value_or(0));
    m_timeToDisplayCCTV_Log = values.f32Field("m_timeToDisplayCCTV_Log").value_or(0);
    for (size_t i = 0, n = values.arraySize("m_local_qty_range"); i < n; i++) {
        const reflx::View e = values.element("m_local_qty_range", i);
        m_local_qty_range.push_back({e.structField("mapId").i32Field("m_value").value_or(0),
                                     e.i32Field("qty_min").value_or(0), e.i32Field("qty_max").value_or(0)});
    }

    m_debug_mode = values.boolField("m_debug_mode").value_or(false);
    m_debug_localMap = values.structField("m_debug_localMap").i32Field("m_value").value_or(0);
}

RessourcesManager::~RessourcesManager() {
    // 0x102C2E00
    if (AIManager* m = AIManager::instance()) m->ressourcesSet(nullptr);
}

RessourcesManager* RessourcesManager::instance() {
    // 0x10169670
    const AIManager* m = AIManager::instance();
    return m ? m->ressources() : nullptr;
}

void RessourcesManager::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

void RessourcesManager::reset() {
    // 0x102C4CF0
    if (object) g_AIFunctionTable->OBJ_ApplyRankSet(object, 0xF);
    spawners_.clear();
    hubs_.clear();
    delivered_ = false;
    map_ = -1;
    if (AIManager* m = AIManager::instance()) m->ressourcesSet(this);
    if (SaveManager* s = saves()) s->ressourcesRestore();  // 0x101BE570 -> 0x102C4F70
}

void RessourcesManager::init() {
    // 0x102C31A0
    delivered_ = false;
}

void RessourcesManager::update(f32 dt) {
    // 0x102C31B0
    Universe* u = Universe::instance();
    bool mapChanged = false;
    if (u && u->gameFlow().mapId() != map_) {
        map_ = u->gameFlow().mapId();
        if (SaveManager* s = saves()) s->scannedHubsRestore();  // 0x101BE5A0 -> 0x102C4EF0
        mapChanged = true;
    }

    Player* gp = gamePlayer();
    const GameManager* game = GameManager::instance();
    if (game && game->hudGaugesShown()) {  // 0x10288C10
        if (waitMap_) {
            if (!u || u->gameFlow().mode() != 2 || !mapChanged) return;
            waitMap_ = false;
            return;
        }

        if (0.0f < delay_) {
            delay_ = delay_ - g_AIFunctionTable->MTH_FloatMin(dt, delay_);  // ABI 759
        } else {
            if (!gp) return;
            if (0.0f < logTime_) {
                logTime_ = logTime_ - g_AIFunctionTable->MTH_FloatMin(dt, logTime_);

                // The menu bank's text 0x82 (the player manager's +0x1000, file 5, 0x100061D0)
                if (Hud* h = gameHud()) h->cctvLogShow(true, menuText(0x82));  // 0x100241F0, 0x1012E9A0
            } else if (logTime_ == 0.0f) {
                if (Hud* h = gameHud()) h->cctvLogShow(false, "");
                logTime_ = -1.0f;
            }
        }
    }

    PlayableActor* actor = gp ? gp->actor : nullptr;
    if (!actor || !actor->inventory()) return;
    if (dealt_) {
        if (!delivered_ && !spawners_.empty() && !hubs_.empty()) {
            deliver(map_);  // 0x102C3410
            delivered_ = true;
        }

        if (dealt_) return;
    }

    // (each frame until the lost weapons' deal finds the Safe House chest)
    dealt_ = lostWeaponsDeal();             // 0x102C3F60
    dealt_ = localDeal() && dealt_;         // 0x102C3EB0 (AND)
    if (SaveManager* s = saves()) s->ressourcesCapture();  // 0x101C0100
    if (dealt_) ressourceLog(1, i32(weapons_.size()), i32(items_.size()));
}

void RessourcesManager::spawnerRegister(RessourceSpawner* spawner) {
    // 0x102C4C20
    if (!spawner) return;
    Spawner e;
    e.spawner = spawner;
    const HUB_CCTV* h = spawner->hubInstance();  // 0x10238F60
    for (const HUB_CCTV* hub : hubs_)
        if (h == hub) {
            e.mapId = hub->mapId();  // +0x30
            e.area = hub->area();    // +0x38
        }
    spawners_.push_back(e);
}

void RessourcesManager::hubRegister(HUB_CCTV* hub) {
    // 0x102C4B70: the spawners whose hub's object is this one's
    for (Spawner& s : spawners_) {
        const HUB_CCTV* h = s.spawner ? s.spawner->hubInstance() : nullptr;
        if (h && h->object == hub->object) {
            s.mapId = hub->mapId();
            s.area = hub->area();
        }
    }

    hubs_.push_back(hub);
}

void RessourcesManager::areaScanned(i32 area) {
    // 0x102C5DB0: the first binding of the area
    for (Binding& b : m_HUB_Maps_Binding)
        if (b.area == area) {
            b.scanned = true;
            break;
        }
    ressourceLog(4, area, 0);
    if (SaveManager* s = saves()) s->scannedHubsCapture();  // 0x101C0130
}

void RessourcesManager::taken(i32 type, i32 count) {
    // 0x102C4D80: on the macro map's current place (+0x7B0)
    const APPMacroMap* mm = macroMap();
    if (!mm) return;
    const i32 place = mm->currentPlace();
    if (u32(type - 1) < 0x55) {
        for (auto it = weapons_.begin(); it != weapons_.end(); ++it)
            if (it->type == type && it->area == place) {
                weapons_.erase(it);  // 0x102C4290
                ressourceLog(3, type, count);
                return;
            }

        return;
    }

    for (auto it = items_.begin(); it != items_.end(); ++it)
        if (it->type == type && it->area == place && it->qty == count) {
            items_.erase(it);
            ressourceLog(3, type, count);
            return;
        }
}

void RessourcesManager::death(f32 delay, f32 log, bool wait) {
    // 0x102C3140 (and 0x102C3090, the reroll, with (0, 6 or 0, 0))
    dealt_ = lostWeaponsDeal();
    dealt_ = localDeal() && dealt_;
    if (SaveManager* s = saves()) s->ressourcesCapture();  // 0x101C0100
    ressourceLog(dealt_ ? 1 : 2, i32(weapons_.size()), i32(items_.size()));
    delay_ = delay;   // +0x120
    logTime_ = log;   // +0x124
    waitMap_ = wait;  // +0x128
}

void RessourcesManager::scannedCount(u8* last, u8* scanned) const {
    // 0x102C4420
    for (const Binding& b : m_HUB_Maps_Binding)
        if (b.scanned) *scanned = u8(*scanned + 1);
    *last = u8(u8(m_HUB_Maps_Binding.size()) - 1);
}

bool RessourcesManager::chestHolds(i32 type) {
    // 0x102C4AB0 -> 0x101C0E70(1, the chest, out)
    const SaveManager* s = saves();
    const std::vector<SaveManager::LootItem>* items = s ? s->lootReadMap(1, kChest) : nullptr;
    if (!items) return false;
    for (const SaveManager::LootItem& i : *items)
        if (i.type == type) return true;

    return false;
}

bool RessourcesManager::lostWeaponsDeal() {
    // 0x102C3F60
    weapons_.clear();
    APPMacroMap* mm = macroMap();  // 0x102AAE70
    if (!mm) return false;

    // The chest's object of the world (the engine interface's vt+0x18 by its key: [I] taken as
    // OBJ_IsLoaded, the world's object of a key) and its loot container
    OBJ* chest = g_AIFunctionTable->OBJ_IsLoaded(kChest);
    if (!chest || !instanceOf<AI_InteractiveObjectCallback>(chest)) return false;  // 0x10093150
    Player* gp = gamePlayer();
    std::vector<i32> seen;
    Inventory* inv = nullptr;

    if (gp) {
        // 0x1019A090: the weapons 1..0x16 seen
        for (i32 t = 1; t < 0x17; t++)
            if (gp->itemIsSeen(t)) seen.push_back(t);
        inv = gp->actor ? gp->actor->inventory() : nullptr;
    }

    for (const i32 t : seen) {
        if (chestHolds(t) || t == 1 || t == 10 || t == 6 || !inv) continue;
        if (inv->countInRange(t, t) != 0) continue;  // 0x1024A3A0(t, t)

        // On the previous survivor's zombie of this map (0x101BCD00: its items, +0x18 / +0x1C)
        bool onZombie = false;
        if (const SaveManager* s = saves(); s && Universe::instance())
            if (const SaveManager::LastZombie* z = s->lastZombieForMap(Universe::instance()->gameFlow().mapId()))
                for (size_t i = 0; i < (z->inventory.size() & 0xFF); i++)  // (its count's byte)
                    if (z->inventory[i].type == t) onZombie = true;
        if (onZombie) continue;
        weapons_.push_back({t, 0, 0});  // 0x1026B9C0
    }

    randomShuffle(weapons_.begin(), weapons_.end());  // 0x102C2180 (rand())

    // Each a random area of the visited macro map levels (0x10214990), MTH_IntRand(0, their count)
    std::vector<i32> areas;
    for (const Binding& b : m_HUB_Maps_Binding)
        if (mm->visited(b.area)) areas.push_back(b.area);
    for (Weapon& w : weapons_) {
        const i64 i = g_AIFunctionTable->MTH_IntRand(0, i64(areas.size()));
        w.area = areas.empty() ? 0 : areas[size_t(i)];  // [I] none visited reads past the list in the DLL
    }

    return true;
}

void RessourcesManager::countsClear() {
    // 0x102C4E60
    for (auto& list : m_global_distribution)
        for (GlobalEntry& e : list) e.qty = 0;
}

bool RessourcesManager::localDeal() {
    // 0x102C3EB0
    items_.clear();
    for (const LocalSetup& s : m_local_qty_range) {
        countsClear();
        const i64 q = g_AIFunctionTable->MTH_IntRand(s.qtyMin, s.qtyMax);
        share(u32(q));  // 0x102C3740
        for (i32 c = 0; c < 4; c++) categoryItems(c, s.mapId);  // 0x102C4480
    }

    return true;
}

void RessourcesManager::share(u32 q) {
    // 0x102C3740, each category in turn: the seen types' entries, then n = floorf((float)(u32)(percent
    // × q) × 0.01 + 0.5) (the SSE floor), one item at a time while n > 0: p = (int)(the random table's
    // value × 100), the entries' percents taken off p going round from the first seen until p <= 0,
    // the last one taken (the entry 0 when p starts at 0 or below) given one
    const Player* gp = gamePlayer();
    for (size_t c = 0; c < 4; c++) {
        std::vector<GlobalEntry>& list = m_global_distribution[c];
        std::vector<u32> idx;
        for (u32 i = 0; i < list.size() && i < 0x100; i++)
            if (gp && gp->itemIsSeen(list[i].type)) idx.push_back(i);  // 0x1019A210
        const u32 product = m_global_cat_distribution[c] * q;
        const f32 x = f32(f64(product)) * 0.01f + 0.5f;
        f32 n = std::floor(x);
        while (0.0f < n) {
            if (idx.empty()) break;
            const f32 r = g_zd_RandomTable.next() * 100.0f;
            i32 p = i32(r);  // FISTP, the truncation
            u32 last = 0;
            u32 d = 0;
            while (0 < p) {
                last = idx[d];
                p -= list[last].percent;
                d = (d + 1) % u32(idx.size());
            }

            list[last].qty++;
            n = n - 1.0f;
        }
    }
}

void RessourcesManager::categoryItems(i32 cat, i32 mapId) {
    // 0x102C4480: each entry's count, one item each: the ammunition's (category 0) quantity the type's
    // m_Pickable_CapacityMax (0x102CB3E0) as a float times the curve at the random table's value,
    // times 0.01 (mulss), truncated (FISTP with the rounding control 0xC00), at most that capacity
    // and at least 1; the others' 1; a random area of the map (0x102C4310, MTH_IntRand(0, their
    // count)). [I] A map without areas (1 and 8 of m_local_qty_range) leaves the area word on the
    // stack as it was: the item before's in the call, 0 at first (docs/deviations.md T161)
    std::vector<GlobalEntry>& list = m_global_distribution[size_t(cat)];
    i32 area = 0;
    for (u32 i = 0; i < list.size() && i < 0x100; i++) {
        for (u32 k = 0; k < list[i].qty && k < 0x100; k++) {
            Item item;
            item.type = list[i].type;
            item.mapId = mapId;
            if (cat == 0) {
                i32 cap = 0;
                if (Player* gp = gamePlayer(); gp && gp->actor && gp->actor->inventory()) {
                    i32 count = 0;
                    if (!gp->actor->inventory()->templatePickable(item.type, &count, &cap, nullptr, nullptr)) cap = 0;
                }

                const f32 v = g_AIFunctionTable->MTH_FloatCurve(m_AmmoQuantity_Curve, g_zd_RandomTable.next());
                const f32 x = v * f32(f64(u32(cap))) * 0.01f;
                const i32 truncated = i32(i64(x));  // FISTP qword, the low word

                item.qty = cap;
                if (truncated <= cap) item.qty = truncated < 1 ? 1 : truncated;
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
    for (const Binding& b : m_HUB_Maps_Binding)
        if (b.mapId == mapId) out.push_back(b.area);

    return out;
}

void RessourcesManager::areaSpawners(i32 area, bool* container, std::vector<Spawner>& out, bool weapons) const {
    // 0x102C49E0
    *container = false;
    for (const Spawner& s : spawners_) {
        if (s.area != area) continue;
        if (s.spawner && s.spawner->flag54() == 1) *container = true;
        if (!weapons || (s.spawner && s.spawner->weaponAllowed())) out.push_back(s);
    }
}

void RessourcesManager::deliver(i32 mapId) {
    // 0x102C3410
    const std::vector<i32> areas = mapAreas(mapId);
    bool container = false;
    u8 next = 0;   // ebp−2: the spawner to try next, kept from area to area
    u8 misses = 0;  // bl: the spawners found full since the last success
    std::vector<Spawner> list;

    // The weapons: each to a weapon spawner of its area at the generator's draw, the area's weapon
    // spawners emptied first (vt+0x68)
    for (u32 a = 0; a < areas.size() && a < 0x100; a++) {
        list.clear();
        areaSpawners(areas[a], &container, list, true);
        if (list.empty()) continue;
        for (Spawner& s : list) s.spawner->emptied();
        for (u32 w = 0; w < weapons_.size() && w < 0x100; w++) {
            if (weapons_[w].area != areas[a]) continue;
            const i32 n = i32(list.size());
            const i32 pick = i32(g_zd_Random.step()) % (n < 0 ? -n : n);
            list[size_t(pick)].spawner->add(weapons_[w].type, 1);  // vt+0x54
            ressourceLog(5, weapons_[w].type, 1, list[size_t(pick)].spawner->object);
        }
    }

    // The items: the area's spawners shuffled (rand()), each item of the area (the items being sorted
    // by map, the first of a later map ends the area) to the next spawner not full, going round
    for (u32 a = 0; a < areas.size() && a < 0x100; a++) {
        list.clear();
        areaSpawners(areas[a], &container, list, false);
        randomShuffle(list.begin(), list.end());  // 0x102C2180
        const u32 n = u32(list.size());
        for (size_t e = 0; e < items_.size(); e++) {
            const Item& item = items_[e];
            if (item.area != areas[a]) continue;
            if (mapId < item.mapId) break;
            bool placed = false;
            while (!placed) {
                if (u32(misses) == n && !container) break;
                if (n <= u32(next)) break;
                RessourceSpawner* s = list[next].spawner;
                if (!s || s->full()) {  // vt+0x64
                    misses = u8(misses + 1);
                } else {
                    s->add(item.type, item.qty);  // vt+0x54
                    s->typeGiven(item.type);      // +0x3C
                    ressourceLog(6, item.type, item.qty, s->object);
                    placed = true;
                    misses = 0;
                }

                next = u8((u32(next) + 1) % n);
            }
        }
    }
}

std::vector<RessourcesManager::Item> RessourcesManager::capture() const {
    // 0x102C5C90
    std::vector<Item> out;
    for (const Weapon& w : weapons_) out.push_back({1, w.type, w.mapId, w.area});
    for (const Item& i : items_) out.push_back(i);

    return out;
}

void RessourcesManager::restore(const std::vector<Item>& saved) {
    // 0x102C4F70
    weapons_.clear();
    items_.clear();
    for (const Item& s : saved) {
        if (s.type == 0 || 0x55 < u32(s.type))
            items_.push_back(s);
        else
            weapons_.push_back({s.type, s.mapId, s.area});
        dealt_ = true;
    }

    msvcSort(weapons_.begin(), weapons_.end(), [](const Weapon& a, const Weapon& b) { return a.mapId < b.mapId; });
    msvcSort(items_.begin(), items_.end(), [](const Item& a, const Item& b) { return a.mapId < b.mapId; });
}

std::vector<i32> RessourcesManager::scannedCapture() const {
    // 0x102C5C10
    std::vector<i32> out;
    for (const Binding& b : m_HUB_Maps_Binding)
        if (b.scanned) out.push_back(b.area);

    return out;
}

void RessourcesManager::scannedRestore(const std::vector<i32>& areas) {
    // 0x102C4EF0
    for (const i32 area : areas)
        for (Binding& b : m_HUB_Maps_Binding)
            if (b.area == area) {
                b.scanned = true;
                break;
            }
}

}  // namespace rabbids
