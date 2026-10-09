#include "rabbids/flow/save_manager.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <string>

#include "core/bytes.h"
#include "core/log.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/universe.h"
#include "rabbids/drc/app_quest_items.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/drc_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {
using reflx::Node;

Node makeNode(const char* name, u8 type, u8 flags) {
    Node n;
    n.hash = reflx::hashName(name);
    n.type = type;
    n.flags = flags;
    return n;
}

Node* find(Node& parent, const char* name) {
    const u32 hash = reflx::hashName(name);
    for (Node& n : parent.children)
        if (n.hash == hash && !n.isBaseClass()) return &n;
    for (Node& n : parent.children)
        if (n.isBaseClass())
            if (Node* f = find(n, name)) return f;
    return nullptr;
}

Node& field(Node& parent, const char* name, u8 type, u8 flags = 4) {
    if (Node* n = find(parent, name)) return *n;
    parent.children.push_back(makeNode(name, type, flags));
    return parent.children.back();
}

Node& objectField(Node& parent, const char* name, const char* className) {
    Node& f = field(parent, name, 0x20);
    if (f.children.empty()) f.children.push_back(makeNode(className, 0x20, 0));
    return f.children.front();
}

void put32(Node& node, u32 value) {
    node.value.resize(4);
    for (u32 i = 0; i < 4; i++) node.value[i] = u8(value >> (8 * i));
}

void putF32(Node& node, f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, sizeof(bits));
    put32(node, bits);
}

void setI32(Node& parent, const char* name, i32 value) { put32(field(parent, name, 5), u32(value)); }
void setU32(Node& parent, const char* name, u32 value) { put32(field(parent, name, 6), value); }
void setF32(Node& parent, const char* name, f32 value) { putF32(field(parent, name, 0x10), value); }
void setBool(Node& parent, const char* name, bool value) { field(parent, name, 0).value = {u8(value)}; }

Node& array(Node& parent, const char* name) {
    Node& a = field(parent, name, 0x20, 0x14);
    a.flags |= 0x10;
    a.arrayHeader[8] = 1;  // shipped reflection arrays' 13-byte header
    a.children.clear();
    a.elements.clear();
    a.value.clear();
    return a;
}

reflx::View viewOf(const Node& n) { return reflx::View({}, &n, {}, nullptr); }

Node sequenceNode(u32 key, const SaveManager::SequencerRecord& r) {
    Node n = makeNode("rabbids_save::SequencerLD", 0x20, 4);
    setU32(objectField(n, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
    setBool(n, "complete", r.complete);
    Node& details = field(n, "details", 2, 0x14);
    details.elements.resize(r.details.size());
    details.value = r.details;
    return n;
}

Node doorNode(u32 key, const SaveManager::DoorRecord& r) {
    Node n = makeNode("rabbids_save::Door", 0x20, 4);
    setU32(objectField(n, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
    field(n, "state", 2).value = {u8(r.state)};
    setU32(n, "unlockedBlockers", r.unlockedBlockers);
    setI32(n, "code", r.digicodeUnlockNumber);
    return n;
}

Node flagNode(const char* className, u32 key, const char* name, bool value) {
    Node n = makeNode(className, 0x20, 4);
    setU32(objectField(n, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
    setBool(n, name, value);
    return n;
}

void note(const char* message) {
    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "%s", message);
    zd_FlowLogAdd(e);
}
}  // namespace

SaveManager::SaveManager(const reflx::View& values) {
    // 0x101B9030 / 0x101C2460: the universe's reflected defaults, copied on a new game.
    if (const Node* n = values.structField("m_DefaultProfile").rawNode()) defaultProfile_ = *n;
    if (const Node* n = values.structField("m_RebirthState").rawNode()) rebirthState_ = *n;
    if (const Node* n = values.structField("m_GlobalSave").rawNode()) global_ = *n;
    if (!defaultProfile_.hash) defaultProfile_ = makeNode("rabbids_save::Profile", 0x20, 8);
    profile_ = defaultProfile_;
}

void SaveManager::init() {
    // 0x101BCE60: the two slot names and the operation machine (idle 9).
    requests_.fill(0);
    state_ = 9;
    if (g_savegame_SaveInterface) {
        std::vector<u8> payload;
        if (g_savegame_SaveInterface->zd_Read("ZombiU_global", payload, 8)) {
            try {
                Node loaded = reflx::decodeNode(payload);
                if (loaded.hash == reflx::hashName("rabbids_save::Global")) global_ = std::move(loaded);
            } catch (const std::exception& e) {
                LOG_WARN("save: global file: %s", e.what());
            }
        }
    }
    const reflx::View g = viewOf(global_);
    progressionMasks_[0] = g.u32Field("progressionMaskChicken").value_or(0);
    progressionMasks_[1] = g.u32Field("progressionMaskNormal").value_or(0);
    progressionMasks_[2] = g.u32Field("progressionMaskSurvival").value_or(0);
}

bool SaveManager::busy() const {
    return state_ != 9 || (g_savegame_SaveInterface && g_savegame_SaveInterface->zd_Busy());
}

void SaveManager::newGame(u32 slot) {
    // 0x101BB750: the default profile is copied, and the slot becomes writable.
    if (slot >= 2) return;
    slot_ = slot;
    profile_ = defaultProfile_;
    worlds_.clear();
    worldNodes_.clear();
    hasProfile_ = true;
    continued_ = false;
    treeRead();
}

bool SaveManager::zd_TestProfileSelect(bool rebirth) {
    // The tools' --profile override must change the SaveManager's state before 0x101BE4F0
    // restores it. Setting only PlayerManager's inventory was overwritten at loading-end.
    newGame(0);
    if (rebirth) {
        if (rebirthState_.hash != reflx::hashName("rabbids_save::PlayerState")) return false;
        Node& player = objectField(profile_, "player", "rabbids_save::Player");
        Node& state = field(player, "state", 0x20);
        state.children = {rebirthState_};
        treeRead();
    }
    return true;
}

bool SaveManager::continueLoad(u32 slot) {
    if (slot >= 2 || !g_savegame_SaveInterface) return false;
    const std::string name = "ZombiU_data_" + std::to_string(slot);
    std::vector<u8> payload;
    if (!g_savegame_SaveInterface->zd_Read(name.c_str(), payload, 2)) return false;
    try {
        Node p = reflx::decodeNode(payload);
        if (p.hash != reflx::hashName("rabbids_save::Profile")) return false;
        profile_ = std::move(p);
    } catch (const std::exception& e) {
        LOG_WARN("save: %s: %s", name.c_str(), e.what());
        return false;
    }
    slot_ = slot;
    hasProfile_ = true;
    continued_ = true;
    treeRead();
    return true;
}

void SaveManager::progressionMaskSet(u32 mode, u32 mask) {
    if (mode < 3) {
        progressionMasks_[mode] = mask;
        static constexpr const char* names[] = {"progressionMaskChicken", "progressionMaskNormal",
                                                "progressionMaskSurvival"};
        setU32(global_, names[mode], mask);
    }
}

void SaveManager::changed() { ++requests_[1]; }

void SaveManager::snapshot() {
    // 0x101C0020 -> 0x101BFD50: the live player, inventory and world records into the current
    // in-memory profile. Area changes call this without a disk save.
    if (!hasProfile_) return;
    if (const PlayerManager* pm = PlayerManager::instance()) {
        if (const PlayableActor* actor = pm->actor()) {
            health_ = actor->healthOf(false);
            hasHealth_ = true;
            if (const DRCManager* drc = DRCManager::instance())
                if (const AppInventory* inv = drc->inventory()) {
                    inventory_.nbSlot = inv->slotCount();
                    inventory_.nbHolster = inv->holsterCount();
                    inventory_.currentItem = inv->currentSlot();
                    inventory_.items.clear();
                    inventory_.hotkeys = 0;
                    for (i32 i = 0; i < 4; i++) {
                        const i32 selected = inv->hotkey(i);
                        inventory_.hotkeys |= u32(selected < 0 ? 31 : selected) << (5 * i);
                    }
                    for (i32 i = 0; i < inv->slotCount(); i++) {
                        const auto& s = inv->slot(i);
                        i32 count = s.count;
                        if (s.type == 0x1F6 || s.type == 0x1F7) count = i32(actor->flashLightBattery());
                        inventory_.items.push_back({s.type, count, s.countMax});
                    }
                    for (i32 i = 0; i < inv->holsterCount(); i++) {
                        const auto& s = inv->holster(i);
                        inventory_.items.push_back({s.type, s.count, s.countMax});
                    }
                }
        }
    }
    if (const MissionManager* mm = MissionManager::instance()) missions_ = mm->saveCapture();
    questCapture();
    treeUpdate();
    note("save: snapshot in memory");
}

void SaveManager::restore() {
    // 0x101BE4F0 -> 0x101BE380: the profile is read before the loading state's set-up creates
    // the actor. Its inventory and health are applied when that new actor is made.
    if (!hasProfile_) return;
    if (PlayerManager* pm = PlayerManager::instance()) pm->zd_InventoryStateSet(&inventory_);
    if (MissionManager* mm = MissionManager::instance()) mm->saveRestore(missions_);
}

void SaveManager::playerApply() {
    if (!hasProfile_ || !hasHealth_) return;
    if (PlayerManager* pm = PlayerManager::instance())
        if (PlayableActor* actor = pm->actor()) actor->healthSet(health_, false, false);
}

void SaveManager::questCapture() {
    // 0x101C00E0 -> 0x10211320: the first 15 regular entries, three document entries,
    // then the backpack, without the UI's empty slots.
    const DRCManager* drc = DRCManager::instance();
    const APPQuestItems* app = drc ? drc->questItems() : nullptr;
    if (!app || !app->isReady()) return;
    quest_.items.clear();
    quest_.missionItems.clear();
    for (i32 i = 0; i < app->savedItemsCount(); i++) {
        const auto& e = app->entry(i);
        if (e.type != -1) quest_.items.push_back({e.type, e.count});
    }
    for (i32 i = 0; i < app->savedDocumentsCount(); i++) {
        const auto& e = app->entry(15 + i);
        if (e.type != -1) quest_.missionItems.push_back({e.type, e.count});
    }
    const auto& backpack = app->entry(APPQuestItems::kBackpack);
    quest_.backpack = {backpack.type, backpack.count};
}

void SaveManager::requestProfileSave() {
    if (hasProfile_) ++requests_[4];  // 0x101BE7D0, +0xEC8
}

void SaveManager::resumeSet(u32 wog, i32 mapId) {
    // 0x101BFC20: the bed picks the state to continue from; the snapshot itself does not.
    resumeWog_ = wog;
    resumeMapId_ = mapId;
    treeUpdate();
}

void SaveManager::sleepComplete(PlayableActor& actor, u32 resumeWog) {
    // 0x100F5150 -> 0x1001E290: refill first so the snapshot stores full gauges.
    actor.healthSet(actor.maxHealth(), false, false);
    actor.flashLightLoad(false, 99.0f);
    snapshot();
    resumeSet(resumeWog, currentMap());
    requestProfileSave();
    note("save: slept at a bed");
}

i32 SaveManager::currentMap() const {
    const Universe* u = Universe::instance();
    const i32 active = u ? const_cast<Universe*>(u)->gameFlow().mapId() : 0;
    // The menu loads the slot before the state/world initialises and MapOverwriter publishes its
    // map id. A saved object's init already needs the resume map's records at that point.
    return active ? active : resumeMapId_;
}

SaveManager::World* SaveManager::currentWorld() {
    const i32 map = currentMap();
    return map ? &worlds_[map] : nullptr;
}

const SaveManager::World* SaveManager::currentWorld() const {
    const i32 map = currentMap();
    const auto it = worlds_.find(map);
    return it != worlds_.end() ? &it->second : nullptr;
}

void SaveManager::sequencerWrite(u32 key, const SequencerRecord& record) {
    if (World* w = currentWorld()) w->sequencers[key] = record;
}

std::optional<SaveManager::SequencerRecord> SaveManager::sequencerRead(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->sequencers.find(key); it != w->sequencers.end()) return it->second;
    return std::nullopt;
}

void SaveManager::doorWrite(u32 key, const DoorRecord& record) {
    if (World* w = currentWorld()) w->doors[key] = record;
}

std::optional<SaveManager::DoorRecord> SaveManager::doorRead(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->doors.find(key); it != w->doors.end()) return it->second;
    return std::nullopt;
}

void SaveManager::spawnerWrite(u32 key, bool dontRespawn) {
    if (World* w = currentWorld()) w->spawners[key] = dontRespawn;
}

bool SaveManager::spawnerDontRespawn(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->spawners.find(key); it != w->spawners.end()) return it->second;
    return false;
}

void SaveManager::ladderWrite(u32 key, bool unfold) {
    if (World* w = currentWorld()) w->ladders[key] = unfold;
}

bool SaveManager::ladderUnfolded(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->ladders.find(key); it != w->ladders.end()) return it->second;
    return false;
}

void SaveManager::pickupWrite(u32 key, bool taken) {
    if (World* w = currentWorld()) w->pickups[key] = taken;
}

bool SaveManager::pickupTaken(u32 key) const {
    if (const World* w = currentWorld())
        if (auto it = w->pickups.find(key); it != w->pickups.end()) return it->second;
    return false;
}

void SaveManager::treeUpdate() {
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& state = objectField(player, "state", "rabbids_save::PlayerState");
    if (hasHealth_) setF32(state, "health", health_);
    if (resumeWog_) put32(field(state, "loadedWog", 0x28), resumeWog_);
    if (resumeMapId_) setI32(objectField(state, "loadedMapId", "data::EnumRef"), "m_value", resumeMapId_);
    Node& layout = objectField(state, "inventoryLayout", "rabbids_save::InventoryLayout");
    setI32(layout, "nb_slot", inventory_.nbSlot);
    setI32(layout, "nb_holster", inventory_.nbHolster);
    setU32(layout, "hotkeyAssignments", inventory_.hotkeys);
    Node templateItem = makeNode("rabbids_save::InventoryItem", 0x20, 4);
    if (Node* old = find(layout, "items"); old && !old->children.empty()) templateItem = old->children.front();
    Node& items = array(layout, "items");
    for (const auto& item : inventory_.items) {
        Node n = templateItem;
        setI32(n, "type", item.type);
        setI32(n, "count", item.count);
        setI32(n, "countMax", item.countMax);
        items.children.push_back(std::move(n));
    }
    setI32(objectField(state, "inventoryState", "rabbids_save::PlayerInventoryState"), "currentItem",
           inventory_.currentItem);
    // 0x101B6F20: QuestItemsState has two QuestItem arrays, lostItems and a backpack item.
    // Retain any loaded lostItems until the dropped-bag class is mirrored.
    Node& quest = objectField(player, "questItemsState", "rabbids_save::QuestItemsState");
    auto putQuestArray = [&](const char* name, const std::vector<QuestItem>& values) {
        Node& a = array(quest, name);
        for (const QuestItem& item : values) {
            Node n = makeNode("rabbids_save::QuestItem", 0x20, 4);
            setI32(n, "type", item.type);
            setI32(n, "count", item.count);
            a.children.push_back(std::move(n));
        }
    };
    putQuestArray("items", quest_.items);
    putQuestArray("missionItems", quest_.missionItems);
    Node& backpack = objectField(quest, "backPackItem", "rabbids_save::QuestItem");
    setI32(backpack, "type", quest_.backpack.type);
    setI32(backpack, "count", quest_.backpack.count);
    Node& worlds = array(profile_, "worlds");
    for (const auto& [mapId, record] : worlds_) {
        Node n = worldNodes_.contains(mapId) ? worldNodes_.at(mapId)
                                             : makeNode("rabbids_save::World", 0x20, 4);
        setI32(objectField(n, "mapId", "data::EnumRef"), "m_value", mapId);
        Node& sequences = array(n, "sequencerLDComplete");
        for (const auto& [key, value] : record.sequencers) sequences.children.push_back(sequenceNode(key, value));
        Node& doors = array(n, "doors");
        for (const auto& [key, value] : record.doors) doors.children.push_back(doorNode(key, value));
        Node& spawners = array(n, "spawnerTemplates");
        for (const auto& [key, value] : record.spawners)
            spawners.children.push_back(flagNode("rabbids_save::SpawnerTemplate", key, "dontRespawn", value));
        Node& ladders = array(n, "ladders");
        for (const auto& [key, value] : record.ladders)
            ladders.children.push_back(flagNode("rabbids_save::Ladder", key, "unfold", value));
        Node& pickups = array(n, "pickableObjects");
        for (const auto& [key, value] : record.pickups)
            pickups.children.push_back(flagNode("rabbids_save::PickableObject", key, "taken", value));
        worlds.children.push_back(std::move(n));
    }
    Node& missions = array(objectField(profile_, "missionProgression", "rabbids_save::MissionProgression"), "missions");
    for (const auto& m : missions_) {
        Node n = makeNode("rabbids_save::Mission", 0x20, 4);
        setI32(objectField(n, "missionId", "data::EnumRef"), "m_value", m.id);
        setBool(n, "active", m.active);
        setBool(n, "validated", m.validated);
        Node& objectives = array(n, "objectives");
        for (const auto& o : m.objectives) {
            Node child = makeNode("rabbids_save::Objective", 0x20, 4);
            setI32(objectField(child, "objectiveId", "data::EnumRef"), "m_value", o.id);
            setBool(child, "active", o.active);
            setBool(child, "validated", o.validated);
            objectives.children.push_back(std::move(child));
        }
        missions.children.push_back(std::move(n));
    }
}

void SaveManager::treeRead() {
    const reflx::View p = viewOf(profile_);
    casual_ = p.boolField("easyMode").value_or(false);
    survivorMode_ = p.boolField("survivorMode").value_or(false);
    const reflx::View state = p.structField("player").structField("state");
    newCharacter_ = state.boolField("newCharacter").value_or(false);
    if (auto value = state.f32Field("health")) { health_ = *value; hasHealth_ = true; }
    else hasHealth_ = false;
    resumeWog_ = state.keyField("loadedWog").value_or(0);
    resumeMapId_ = state.structField("loadedMapId").i32Field("m_value").value_or(0);
    const reflx::View layout = state.structField("inventoryLayout");
    inventory_.nbSlot = layout.i32Field("nb_slot").value_or(0);
    inventory_.nbHolster = layout.i32Field("nb_holster").value_or(0);
    inventory_.hotkeys = layout.u32Field("hotkeyAssignments").value_or(0xFFFFFFFF);
    inventory_.items.clear();
    for (size_t i = 0, n = layout.arraySize("items"); i < n; i++) {
        const reflx::View it = layout.element("items", i);
        inventory_.items.push_back({it.i32Field("type").value_or(-1), it.i32Field("count").value_or(0),
                                    it.i32Field("countMax").value_or(0)});
    }
    inventory_.currentItem = state.structField("inventoryState").i32Field("currentItem").value_or(-1);
    const reflx::View quest = p.structField("player").structField("questItemsState");
    auto readQuestArray = [&](const char* name, std::vector<QuestItem>& out) {
        out.clear();
        for (size_t i = 0, n = quest.arraySize(name); i < n; i++) {
            const reflx::View q = quest.element(name, i);
            out.push_back({q.i32Field("type").value_or(-1), q.i32Field("count").value_or(0)});
        }
    };
    readQuestArray("items", quest_.items);
    readQuestArray("missionItems", quest_.missionItems);
    const reflx::View backpack = quest.structField("backPackItem");
    quest_.backpack = {backpack.i32Field("type").value_or(-1), backpack.i32Field("count").value_or(0)};
    worlds_.clear();
    worldNodes_.clear();
    for (size_t i = 0, count = p.arraySize("worlds"); i < count; i++) {
        const reflx::View world = p.element("worlds", i);
        const i32 map = world.structField("mapId").i32Field("m_value").value_or(0);
        if (!map) continue;
        if (const Node* raw = world.rawNode()) worldNodes_[map] = *raw;
        World& w = worlds_[map];
        for (size_t k = 0, n = world.arraySize("sequencerLDComplete"); k < n; k++) {
            const reflx::View v = world.element("sequencerLDComplete", k);
            const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (!key) continue;
            SequencerRecord r;
            r.complete = v.boolField("complete").value_or(false);
            for (size_t d = 0, dn = v.arraySize("details"); d < dn; d++)
                r.details.push_back(v.byteElement("details", d).value_or(0));
            w.sequencers[key] = std::move(r);
        }
        for (size_t k = 0, n = world.arraySize("doors"); k < n; k++) {
            const reflx::View v = world.element("doors", k);
            const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (key) w.doors[key] = {i32(v.u32Field("state").value_or(0)), v.u32Field("unlockedBlockers").value_or(0),
                                     v.i32Field("code").value_or(-1)};
        }
        for (size_t k = 0, n = world.arraySize("spawnerTemplates"); k < n; k++) {
            const reflx::View v = world.element("spawnerTemplates", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                w.spawners[key] = v.boolField("dontRespawn").value_or(false);
        }
        for (size_t k = 0, n = world.arraySize("ladders"); k < n; k++) {
            const reflx::View v = world.element("ladders", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                w.ladders[key] = v.boolField("unfold").value_or(false);
        }
        for (size_t k = 0, n = world.arraySize("pickableObjects"); k < n; k++) {
            const reflx::View v = world.element("pickableObjects", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                w.pickups[key] = v.boolField("taken").value_or(false);
        }
    }
    missions_.clear();
    const reflx::View savedMissions = p.structField("missionProgression");
    for (size_t i = 0, n = savedMissions.arraySize("missions"); i < n; i++) {
        const reflx::View v = savedMissions.element("missions", i);
        MissionManager::SaveMission m;
        m.id = v.structField("missionId").i32Field("m_value").value_or(0);
        m.active = v.boolField("active").value_or(false);
        m.validated = v.boolField("validated").value_or(false);
        for (size_t k = 0, on = v.arraySize("objectives"); k < on; k++) {
            const reflx::View o = v.element("objectives", k);
            m.objectives.push_back({o.structField("objectiveId").i32Field("m_value").value_or(0),
                                    o.boolField("active").value_or(false),
                                    o.boolField("validated").value_or(false)});
        }
        if (m.id) missions_.push_back(std::move(m));
    }
}

bool SaveManager::writeProfileFiles() {
    if (!g_savegame_SaveInterface) return false;
    treeUpdate();
    const std::string suffix = std::to_string(slot_);
    const std::vector<u8> data = reflx::encodeNode(profile_);
    Node info = makeNode("rabbids_save::ProfileInfo", 0x20, 8);
    const reflx::View p = viewOf(profile_);
    const reflx::View player = p.structField("player");
    const reflx::View state = player.structField("state");
    const reflx::View stats = player.structField("stats");
    setU32(info, "version", p.u32Field("version").value_or(0));
    setBool(info, "gameover", p.boolField("gameover").value_or(false));
    setBool(info, "dead", hasHealth_ && health_ == 0.0f);
    setBool(info, "easyMode", casual_);
    setBool(info, "survivorMode", survivorMode_);
    // 0x101BF100: current play time plus the survivor stats' combined time, score and deaths.
    setF32(info, "playTime", state.f32Field("playTime").value_or(0) +
                                  stats.f32Field("combinedPlayTime").value_or(0));
    setU32(info, "score", state.u32Field("score").value_or(0));
    setU32(info, "deaths", stats.u32Field("deaths").value_or(0));
    // 0x103019D0 provides local time; 0x101BF100 retains year, month, day, hour, min, sec.
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    Node& date = objectField(info, "dateAndTime", "rabbids_save::DateAndTime");
    setI32(date, "year", local.tm_year + 1900);
    setI32(date, "month", local.tm_mon + 1);
    setI32(date, "day", local.tm_mday);
    setI32(date, "hour", local.tm_hour);
    setI32(date, "min", local.tm_min);
    setI32(date, "sec", local.tm_sec);
    // The `head` and visited-level mask come from SaveManager lists that are not mirrored.
    const std::vector<u8> summary = reflx::encodeNode(info);
    const bool a = g_savegame_SaveInterface->zd_Write(("ZombiU_data_" + suffix).c_str(), data.data(), u32(data.size()), 2);
    const bool b = g_savegame_SaveInterface->zd_Write(("ZombiU_info_" + suffix).c_str(), summary.data(), u32(summary.size()), 2);
    return a && b;
}

void SaveManager::update() {
    // 0x101BBC70 / 0x101C0280: idle state 9 takes the first pending counter; its operation runs
    // on the next update. The host file job is synchronous; the game still sees the busy state.
    if (state_ == 9) {
        for (size_t i = 0; i < requests_.size(); i++)
            if (requests_[i]) {
                static constexpr i32 states[] = {0x11, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10};
                state_ = states[i];
                break;
            }
        return;
    }
    const i32 active = state_;
    size_t index = 0;
    static constexpr i32 states[] = {0x11, 0xA, 0xB, 0xC, 0xD, 0xE, 0xF, 0x10};
    while (index < requests_.size() && states[index] != active) index++;
    if (index < requests_.size() && requests_[index]) --requests_[index];
    if (active == 0xD) {
        if (!writeProfileFiles()) LOG_WARN("save: profile files not written");
    } else if (active == 0xA && g_savegame_SaveInterface) {
        const std::vector<u8> data = reflx::encodeNode(global_);
        g_savegame_SaveInterface->zd_Write("ZombiU_global", data.data(), u32(data.size()), 8);
    }
    state_ = 9;
}

}  // namespace rabbids
