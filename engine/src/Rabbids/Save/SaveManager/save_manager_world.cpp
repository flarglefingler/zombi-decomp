#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Save/SaveManager/SaveRecordNodes.h"

#include "Rabbids/UserInterface/GamePad/GameManual/APPGameManual.h"
#include "Rabbids/UserInterface/GamePad/Notebook/APPNotebook.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Managers/RessourcesManager.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include "Gear/Logging/DebugSwitches.h"

namespace Rabbids {

using namespace save_detail;

namespace {
// Tools: ZD_DOOR_SAVE_TRACE prints each door record written (0x101BFB20) and read (0x101BDFA0) with the map
// it goes to or comes from (GF+0xA8), so a door that comes up in another state than the player left it can
// be traced to a record missing in a map or written under another one (docs/gpe/doors.md 11.4)
bool doorSaveTrace() {
    static const bool on = Gear::switchGet("ZD_DOOR_SAVE_TRACE") != nullptr;
    return on;
}
}  // namespace

SaveManager::World* SaveManager::currentWorld() {
    const i32 map = currentMap();
    return map ? &recordForWrite(worlds_, map) : nullptr;
}

const SaveManager::World* SaveManager::currentWorld() const {
    const i32 map = currentMap();
    return recordFind(worlds_, map);
}

void SaveManager::sequencerWrite(u32 key, const SequencerRecord& record) {
    if (World* w = currentWorld()) recordForWrite(w->sequencers, key) = record;
}

std::optional<SaveManager::SequencerRecord> SaveManager::sequencerRead(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->sequencers, key)) return *value;
    return std::nullopt;
}

void SaveManager::doorWrite(u32 key, const DoorRecord& record) {
    if (doorSaveTrace())
        std::fprintf(stderr, "door save write %08X map %d state %d released %#x code %d%s\n", key, currentMap(),
                     record.state, record.unlockedBlockers, record.digicodeUnlockNumber,
                     currentMap() ? "" : " (no map: not written)");
    if (World* w = currentWorld()) recordForWrite(w->doors, key) = record;
}

std::optional<SaveManager::DoorRecord> SaveManager::doorRead(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->doors, key)) {
            if (doorSaveTrace())
                std::fprintf(stderr, "door save read %08X map %d state %d released %#x code %d\n", key, currentMap(),
                             value->state, value->unlockedBlockers, value->digicodeUnlockNumber);
            return *value;
        }
    if (doorSaveTrace()) {
        // A miss: where else the key has a record, and whether the map is the game flow's or the resume map's fallback
        // (currentMap(): GF+0xA8 is 0 until a level change or a MapOverwriter publishes it)
        std::string elsewhere;
        for (const auto& [map, world] : worlds_)
            if (recordFind(world.doors, key)) elsewhere += " map " + std::to_string(map);
        const Universe* u = Universe::instance();
        const bool fallback = !(u && const_cast<Universe*>(u)->gameFlow().mapId());
        std::fprintf(stderr, "door save read %08X map %d: no record%s%s%s\n", key, currentMap(),
                     fallback ? " (the game flow's map is 0: the resume map's)" : "",
                     elsewhere.empty() ? "" : "; a record in", elsewhere.c_str());
    }

    return std::nullopt;
}

void SaveManager::spawnerWrite(u32 key, bool dontRespawn) {
    if (World* w = currentWorld()) recordForWrite(w->spawners, key) = dontRespawn;
}

void SaveManager::activatorWrite(u32 key, bool done) {
    if (World* w = currentWorld()) recordForWrite(w->activators, key) = done;
}

bool SaveManager::activatorDone(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->activators, key)) return *value;
    return false;
}

bool SaveManager::spawnerDontRespawn(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->spawners, key)) return *value;
    return false;
}

void SaveManager::ladderWrite(u32 key, bool unfold) {
    if (World* w = currentWorld()) recordForWrite(w->ladders, key) = unfold;
}

bool SaveManager::ladderUnfolded(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->ladders, key)) return *value;
    return false;
}

void SaveManager::pickupWrite(u32 key, bool taken) {
    if (World* w = currentWorld()) recordForWrite(w->pickups, key) = taken;
}

bool SaveManager::pickupTaken(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->pickups, key)) return *value;
    return false;
}

void SaveManager::lootWrite(u32 key, const std::vector<LootItem>& items) {
    if (World* w = currentWorld()) recordForWrite(w->loots, key) = items;
}

const std::vector<SaveManager::LootItem>* SaveManager::lootRead(u32 key) const {
    // 0x101BE180 looks in the current map's world only (0x101BCC80: none made)
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->loots, key)) return value;
    return nullptr;
}

void SaveManager::dialogWrite(u32 key, u32 index) {
    if (World* w = currentWorld()) recordForWrite(w->dialogs, key) = index;
}

const std::vector<SaveManager::LootItem>* SaveManager::lootReadMap(i32 map, u32 key) const {
    // 0x101C0E70: the first world of that map id (+0xD44, 0xD8 each) with a record of the key
    if (const World* world = recordFind(worlds_, map)) return recordFind(world->loots, key);
    return nullptr;
}

void SaveManager::hubWrite(u32 key, bool scanned) {
    // 0x101C0220 -> 0x101B7550: find or append in the current world's +0x98 list.
    if (World* world = currentWorld()) recordForWrite(world->hubs, key) = scanned;
}

bool SaveManager::hubScanned(u32 key) const {
    // 0x101BE770: false without a record in the current map.
    if (const World* world = currentWorld())
        if (const auto* value = recordFind(world->hubs, key)) return *value;
    return false;
}

void SaveManager::c4Write(u32 key, bool exploded) {
    if (World* w = currentWorld()) recordForWrite(w->c4Walls, key) = exploded;
}

bool SaveManager::c4Exploded(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->c4Walls, key)) return *value;
    return false;
}

void SaveManager::mountedWeaponWrite(u32 key, i32 ammunition) {
    // 0x101BFC60 -> 0x101B73F0: World+0x88, append on first use.
    if (World* world = currentWorld()) recordForWrite(world->mountedWeapons, key) = ammunition;
}

void SaveManager::mountedWeaponRead(u32 key, i32& ammunition) const {
    // 0x101BE290: a missing map or weapon record leaves the caller's start ammo intact.
    if (const World* world = currentWorld()) {
        if (const auto* value = recordFind(world->mountedWeapons, key)) ammunition = *value;
    }
}

void SaveManager::scannerWrite(u32 key, u32 state) {
    // 0x101C0160 -> 0x101B73F0(+0xB8), 0x101E07C0 supplies the compact state.
    if (World* world = currentWorld()) recordForWrite(world->scanners, key) = state;
}

std::optional<u32> SaveManager::scannerRead(u32 key) const {
    // 0x101BE5D0: absence differs from a saved state of zero.
    if (const World* world = currentWorld())
        if (const auto* value = recordFind(world->scanners, key)) return *value;
    return std::nullopt;
}

void SaveManager::hordeWrite(u32 key, u32 waves) {
    // 0x101BFB90 -> 0x101B73F0(+0xA8).
    if (World* world = currentWorld()) recordForWrite(world->hordes, key) = waves;
}

bool SaveManager::hordeRead(u32 key) const {
    // 0x101BE0D0 returns setne AL; 0x10171940 zero-extends AL. The original loses the mask.
    if (const World* world = currentWorld())
        if (const auto* value = recordFind(world->hordes, key)) return *value != 0;
    return false;
}

void SaveManager::notebookCapture(const APPNotebook* app) {
    // 0x101BFC80: with the notebook, its lists' acquired pages into +0xE04 (0x1021A540)
    if (!app) return;
    const auto lists = app->capture();
    for (size_t l = 0; l < lists.size(); l++) notebook_[l] = lists[l];
}

void SaveManager::notebookRestore(APPNotebook* app) const {
    // 0x101BE2F0: with the notebook, its pages of +0xE04's acquired (0x1021A420)
    if (!app) return;
    std::array<std::vector<std::pair<i32, u32>>, APPNotebook::kLists> lists;
    for (size_t l = 0; l < lists.size(); l++) lists[l] = notebook_[l];
    app->restore(lists);
}

void SaveManager::gameManualCapture(const APPGameManual* app) {
    // 0x101BFB40: with the manual, its lists' acquired pages into +0xDB4 (0x102345B0)
    if (!app) return;
    const auto lists = app->capture();
    for (size_t l = 0; l < lists.size(); l++) gameManual_[l] = lists[l];
}

void SaveManager::gameManualRestore(APPGameManual* app) const {
    // 0x101BE080: with the manual, its pages of +0xDB4's acquired (0x102344D0)
    if (!app) return;
    APPGameManual::Saved lists;
    for (size_t l = 0; l < lists.size(); l++) lists[l] = gameManual_[l];
    app->restore(lists);
}

void SaveManager::ressourcesCapture() {
    // 0x101C0100: with the resources manager, its lists into +0xD90 (0x102C5C90: emptied first)
    const RessourcesManager* m = RessourcesManager::instance();
    if (!m) return;
    ressources_.clear();
    for (const RessourcesManager::Item& r : m->capture()) ressources_.push_back({r.qty, r.type, r.mapId, r.area});
}

void SaveManager::ressourcesRestore() {
    // 0x101BE570: with the resources manager, its lists from +0xD90 (0x102C4F70)
    RessourcesManager* m = RessourcesManager::instance();
    if (!m) return;
    std::vector<RessourcesManager::Item> saved;
    for (const Ressource& r : ressources_) saved.push_back({r.qty, r.type, r.mapId, r.area});
    m->restore(saved);
}

void SaveManager::scannedHubsCapture() {
    // 0x101C0130: with the resources manager, its scanned areas into +0xDA4 (0x102C5C10)
    if (const RessourcesManager* m = RessourcesManager::instance()) scannedHubs_ = m->scannedCapture();
}

void SaveManager::scannedHubsRestore() {
    // 0x101BE5A0: with the resources manager, the areas of +0xDA4 scanned (0x102C4EF0)
    if (RessourcesManager* m = RessourcesManager::instance()) m->scannedRestore(scannedHubs_);
}

std::optional<u32> SaveManager::dialogRead(u32 key) const {
    if (const World* w = currentWorld())
        if (const auto* value = recordFind(w->dialogs, key)) return *value;
    return std::nullopt;
}

}  // namespace Rabbids
