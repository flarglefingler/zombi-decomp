#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Save/SaveManager/SaveRecordNodes.h"

#include <ctime>
#include "Gear/Core/Bytes.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace Rabbids {

using namespace save_detail;

void SaveManager::treeUpdate() {
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& state = objectField(player, "state", "rabbids_save::PlayerState");
    if (hasHealth_) setF32(state, "health", health_);
    if (resumeWog_) setKey(state, "loadedWog", resumeWog_);
    if (resumeMapId_) setI32(objectField(state, "loadedMapId", "data::EnumRef"), "m_value", resumeMapId_);
    Node& layout = objectField(state, "inventoryLayout", "rabbids_save::InventoryLayout");
    setU32(layout, "nb_slot", u32(inventory_.nbSlot));
    setU32(layout, "nb_holster", u32(inventory_.nbHolster));
    setU32(layout, "hotkeyAssignments", inventory_.hotkeys);
    Node templateItem = makeNode("rabbids_save::InventoryLayoutItem", 0x20, 4);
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
    if (const PlayerManager* pm = PlayerManager::instance()) usedCharacters_ = pm->survivorUsed();
    if (!usedCharacters_.empty()) {
        charactersSet(profile_, usedCharacters_);
    }

    // 0x101B6F20: QuestItemsState's items, missionItems (QuestItem arrays), lostItems (QuestItemLost)
    // and backPackItem
    Node& quest = objectField(player, "questItemsState", "rabbids_save::QuestItemsState");
    auto putQuestArray = [&](const char* name, const std::vector<QuestItem>& values) {
        Node& a = array(quest, name);
        for (const QuestItem& item : values) {
            Node n = makeNode("rabbids_save::QuestItem", 0x20, 4);
            setI32(n, "type", item.type);
            setU32(n, "count", u32(item.count));
            a.children.push_back(std::move(n));
        }
    };

    putQuestArray("items", quest_.items);
    putQuestArray("missionItems", quest_.missionItems);

    // rabbids_save::QuestItemLost (0x101B6E10): items (QuestItems), world (data::EnumRef), position
    // (a vec3), id (a u32)
    Node& lost = array(quest, "lostItems");
    for (const QuestItemLost& r : quest_.lostItems) {
        Node n = makeNode("rabbids_save::QuestItemLost", 0x20, 4);
        Node& items = array(n, "items");
        for (const QuestItem& item : r.items) {
            Node e = makeNode("rabbids_save::QuestItem", 0x20, 4);
            setI32(e, "type", item.type);
            setU32(e, "count", u32(item.count));
            items.children.push_back(std::move(e));
        }

        setI32(objectField(n, "world", "data::EnumRef"), "m_value", r.world);
        setVec3(n, "position", r.position);
        setU32(n, "id", r.id);
        lost.children.push_back(std::move(n));
    }

    Node& backpack = objectField(quest, "backPackItem", "rabbids_save::QuestItem");
    setI32(backpack, "type", quest_.backpack.type);
    setU32(backpack, "count", u32(quest_.backpack.count));
    setI32(player, "DRC_Level", drcLevel_);  // 0x101C4160's field at +0x23C (type 5)

    // Profile +0x2BC (0x101C6930): rabbids_save::GameManual's five lists of rabbids_save::PageGameManual
    // (0x101C6E50: m_PageId, a data::EnumRef, +0; m_Pageacquired, a bool, +8)
    static constexpr const char* kGameManualLists[5] = {"m_controlList", "m_survivalRulesList", "m_prepperPadList",
                                                        "m_backpackList", "m_safehouseList"};
    Node& gameManual = objectField(profile_, "gamemanual", "rabbids_save::GameManual");

    for (size_t l = 0; l < 5; l++) {
        Node& list = array(gameManual, kGameManualLists[l]);
        for (const auto& page : gameManual_[l]) {
            Node n = makeNode("rabbids_save::PageGameManual", 0x20, 4);
            Node& id = objectField(n, "m_PageId", "data::EnumRef");
            setI32(id, "m_value", page.first);
            setKey(id, "m_enumKey", page.second);
            setBool(n, "m_Pageacquired", true);
            list.children.push_back(std::move(n));
        }
    }

    // Profile +0x30C (0x101C6C00): rabbids_save::Notebook's six lists of rabbids_save::PageNotebook
    // (0x101C6F00: m_PageId, a data::EnumRef, +0; m_Pageacquired, a bool, +8)
    static constexpr const char* kNotebookLists[6] = {"m_letterDeeList",     "m_newspapersList",
                                                      "m_queenLettersList",  "m_prophecyNotesList",
                                                      "m_survivorNotesList", "m_variousItemsList"};
    Node& notebook = objectField(profile_, "notebook", "rabbids_save::Notebook");

    for (size_t l = 0; l < 6; l++) {
        Node& list = array(notebook, kNotebookLists[l]);
        for (const auto& page : notebook_[l]) {
            Node n = makeNode("rabbids_save::PageNotebook", 0x20, 4);
            Node& id = objectField(n, "m_PageId", "data::EnumRef");
            setI32(id, "m_value", page.first);
            setKey(id, "m_enumKey", page.second);
            setBool(n, "m_Pageacquired", true);
            list.children.push_back(std::move(n));
        }
    }

    // rabbids_save::MacromapState (0x101B6AF0): the macro map's record (+0xCC8), every field a u32
    Node& macromap = objectField(player, "macromapState", "rabbids_save::MacromapState");
    u32sSet(macromap, "visibleLevelParts", macromap_.visibleLevelParts);
    u32sSet(macromap, "visibleShelter", macromap_.visibleShelter);
    u32sSet(macromap, "visibleSewer", macromap_.visibleSewer);
    u32sSet(macromap, "visibleLinks", macromap_.visibleLinks);
    u32sSet(macromap, "visibleNames", macromap_.visibleNames);
    u32sSet(macromap, "visiblePins", macromap_.visiblePins);
    setU32(macromap, "zombiePlayerLevel", u32(macromap_.zombiePlayerLevel));
    setU32(macromap, "objectiveLevel", u32(macromap_.objectiveLevel));
    setU32(macromap, "missionItemsLevel", u32(macromap_.missionItemsLevel));
    setU32(macromap, "currentShelter", u32(macromap_.currentShelter));
    setU32(macromap, "currentLevel", u32(macromap_.currentLevel));

    // rabbids_save::Shortcuts (0x101C7980): unlockedShortcuts, the ids of +0xD50
    Node& unlocked = field(objectField(profile_, "shortcuts", "rabbids_save::Shortcuts"), "unlockedShortcuts", 5, 0x14);
    unlocked.flags |= 0x10;
    unlocked.arrayHeader[8] = 1;
    i32sSet(unlocked, shortcuts_);

    // Profile +0x298 (0x101C7840): rabbids_save::RessourceDistribution's ressourceDistribution, each a
    // rabbids_save::Ressource (0x101C7730: qty +0, ressourceType +4, mapId +8, areaId +0xC, u32s);
    // deeLettersUnlocked (+0x10) is the CCTV filter unlocked by Exec_CCTV_UnlockDeeLetters.
    Node& distribution = objectField(profile_, "ressourceDistribution", "rabbids_save::RessourceDistribution");
    setBool(distribution, "deeLettersUnlocked", deeLettersUnlocked_);
    Node& ressources = array(distribution, "ressourceDistribution");
    for (const Ressource& r : ressources_) {
        Node n = makeNode("rabbids_save::Ressource", 0x20, 4);
        setU32(n, "qty", u32(r.qty));
        setU32(n, "ressourceType", u32(r.type));
        setU32(n, "mapId", u32(r.mapId));
        setU32(n, "areaId", u32(r.area));
        ressources.children.push_back(std::move(n));
    }

    // Profile +0x2AC (0x101C78F0): rabbids_save::ScannedHUB's scannedHub, packed i32s (0x101C5D10)
    Node& hubs = field(objectField(profile_, "HUBStatus", "rabbids_save::ScannedHUB"), "scannedHub", 5, 0x14);
    hubs.flags |= 0x10;
    hubs.arrayHeader[8] = 1;
    hubs.children.clear();
    hubs.elementSize = 4;
    hubs.elements.clear();
    hubs.value.clear();
    for (size_t i = 0; i < scannedHubs_.size(); i++) {
        hubs.elements.push_back(i * 4);
        for (u32 b = 0; b < 4; b++) hubs.value.push_back(u8(u32(scannedHubs_[i]) >> (8 * b)));
    }

    Node& worlds = array(profile_, "worlds");
    for (const auto& [mapId, record] : worlds_) {
        Node n = worldNodes_.contains(mapId) ? worldNodes_.at(mapId) : makeNode("rabbids_save::World", 0x20, 4);
        setI32(objectField(n, "mapId", "data::EnumRef"), "m_value", mapId);
        Node& sequences = array(n, "sequencerLDComplete");
        for (const auto& [key, value] : record.sequencers) sequences.children.push_back(sequenceNode(key, value));
        Node& doors = array(n, "doors");
        for (const auto& [key, value] : record.doors) doors.children.push_back(doorNode(key, value));
        Node& spawners = array(n, "spawnerTemplates");
        for (const auto& [key, value] : record.spawners)
            spawners.children.push_back(flagNode("rabbids_save::SpawnerTemplate", key, "dontRespawn", value));

        // 0x101CA380: rabbids_save::ActivatorEvent is {aiRef, done}; the
        // list lives at rabbids_save::World+0x48 (0x101CAD00).
        Node& activators = array(n, "activatorEvents");
        for (const auto& [key, done] : record.activators)
            activators.children.push_back(flagNode("rabbids_save::ActivatorEvent", key, "done", done));
        Node& ladders = array(n, "ladders");
        for (const auto& [key, value] : record.ladders)
            ladders.children.push_back(flagNode("rabbids_save::Ladder", key, "unfold", value));
        Node& pickups = array(n, "pickableObjects");
        for (const auto& [key, value] : record.pickups)
            pickups.children.push_back(flagNode("rabbids_save::PickableObject", key, "taken", value));

        // rabbids_save::LootInventory (0x101CA8B0: aiRef +0, inventory +4) and
        // rabbids_save::DialogByMission (0x101CA4E0: aiRef +0, index +4, a u32)
        Node& walls = array(n, "C4Walls");
        for (const auto& [key, exploded] : record.c4Walls)
            walls.children.push_back(flagNode("rabbids_save::C4Wall", key, "explosed", exploded));
        Node& mountedWeapons = array(n, "mountedWeapons");
        for (const auto& [key, ammunition] : record.mountedWeapons) {
            Node r = makeNode("rabbids_save::SaveMountedWeapon", 0x20, 4);
            setKey(objectField(r, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
            setI32(r, "ammoRemaining", ammunition);
            mountedWeapons.children.push_back(std::move(r));
        }

        Node& hubRecords = array(n, "hub");
        for (const auto& [key, scanned] : record.hubs)
            hubRecords.children.push_back(flagNode("rabbids_save::HUB_CCTV", key, "scanned", scanned));
        Node& scanners = array(n, "scannerPickables");
        for (const auto& [key, state] : record.scanners) {
            Node r = makeNode("rabbids_save::ScannerPickable", 0x20, 4);
            setKey(objectField(r, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
            setU32(r, "state", state);
            scanners.children.push_back(std::move(r));
        }

        Node& hordes = array(n, "hordes");
        for (const auto& [key, waves] : record.hordes) {
            Node r = makeNode("rabbids_save::Horde", 0x20, 4);
            setKey(objectField(r, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
            setU32(r, "state", waves);
            hordes.children.push_back(std::move(r));
        }

        Node& loots = array(n, "lootInventories");
        for (const auto& [key, items] : record.loots) {
            Node r = makeNode("rabbids_save::LootInventory", 0x20, 4);
            setKey(objectField(r, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
            Node& list = array(objectField(r, "inventory", "rabbids_save::InventoryContent"), "items");
            for (const LootItem& item : items) {
                Node e = makeNode("rabbids_save::Item", 0x20, 4);
                setI32(e, "type", item.type);
                setU32(e, "count", u32(item.count));
                list.children.push_back(std::move(e));
            }

            loots.children.push_back(std::move(r));
        }

        Node& dialogs = array(n, "dialogsByMission");
        for (const auto& [key, index] : record.dialogs) {
            Node r = makeNode("rabbids_save::DialogByMission", 0x20, 4);
            setKey(objectField(r, "aiRef", "rabbids_save::AIModelRef"), "ownerKey", key);
            setU32(r, "index", index);
            dialogs.children.push_back(std::move(r));
        }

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
    const reflx::View spawn = state.structField("character").structField("m_SpawnData");
    family_ = spawn.structField("m_Family").i32Field("m_value").value_or(0);
    kind_ = spawn.structField("m_Template").i32Field("m_value").value_or(0);
    shape_ = spawn.i32Field("m_ShapeIdx").value_or(-1);
    voice_ = spawn.i32Field("m_BankSoundIndex").value_or(-1);
    if (auto value = state.f32Field("health")) {
        health_ = *value;
        hasHealth_ = true;
    } else
        hasHealth_ = false;

    resumeWog_ = state.keyField("loadedWog").value_or(0);
    resumeMapId_ = state.structField("loadedMapId").i32Field("m_value").value_or(0);
    const reflx::View layout = state.structField("inventoryLayout");
    inventory_.nbSlot = layout.i32Field("nb_slot").value_or(0);
    inventory_.nbHolster = layout.i32Field("nb_holster").value_or(0);
    inventory_.hotkeys = layout.u32Field("hotkeyAssignments").value_or(0xFFFFFFFF);
    inventory_.items.clear();
    for (size_t i = 0, n = layout.arraySize("items"); i < n; i++) {
        const reflx::View it = layout.element("items", i);
        inventory_.items.push_back(
            {it.i32Field("type").value_or(-1), it.i32Field("count").value_or(0), it.i32Field("countMax").value_or(0)});
    }

    inventory_.currentItem = state.structField("inventoryState").i32Field("currentItem").value_or(-1);
    usedCharacters_.clear();
    const reflx::View savedCharacters = p.structField("playerManager");
    for (size_t i = 0, n = savedCharacters.arraySize("characters"); i < n; i++)
        usedCharacters_.push_back(savedCharacters.element("characters", i).boolField("seen").value_or(false));
    lastZombie_ = {};
    const reflx::View zombie = p.structField("player").structField("lastZombie");
    lastZombie_.map = zombie.structField("world").i32Field("m_value").value_or(0);
    lastZombie_.position = zombie.vec3Field("position").value_or(Gear::Vec3{});
    lastZombie_.fake = zombie.boolField("fakePlayerZombie").value_or(false);
    lastZombie_.infected = zombie.boolField("m_IsInfected").value_or(false);
    lastZombie_.backpackLevel = zombie.i32Field("backpackLevel").value_or(0);
    lastZombie_.score = zombie.u32Field("ScoreWhenDead").value_or(0);
    if (const Node* dna = zombie.structField("CharacterDNA").rawNode()) lastZombie_.dna = *dna;
    const reflx::View zombieItems = zombie.structField("inventory");
    for (size_t i = 0, n = zombieItems.arraySize("items"); i < n; i++) {
        const reflx::View item = zombieItems.element("items", i);
        lastZombie_.inventory.push_back({item.i32Field("type").value_or(-1), item.i32Field("count").value_or(0)});
    }

    drcLevel_ = p.structField("player").i32Field("DRC_Level").value_or(0);
    static constexpr const char* kGameManualLists[5] = {"m_controlList", "m_survivalRulesList", "m_prepperPadList",
                                                        "m_backpackList", "m_safehouseList"};
    const reflx::View gameManual = p.structField("gamemanual");

    for (size_t l = 0; l < 5; l++) {
        gameManual_[l].clear();
        for (size_t i = 0, n = gameManual.arraySize(kGameManualLists[l]); i < n; i++) {
            const reflx::View id = gameManual.element(kGameManualLists[l], i).structField("m_PageId");
            gameManual_[l].push_back({id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)});
        }
    }

    static constexpr const char* kNotebookLists[6] = {"m_letterDeeList",     "m_newspapersList",
                                                      "m_queenLettersList",  "m_prophecyNotesList",
                                                      "m_survivorNotesList", "m_variousItemsList"};
    const reflx::View notebook = p.structField("notebook");

    for (size_t l = 0; l < 6; l++) {
        notebook_[l].clear();
        for (size_t i = 0, n = notebook.arraySize(kNotebookLists[l]); i < n; i++) {
            const reflx::View id = notebook.element(kNotebookLists[l], i).structField("m_PageId");
            notebook_[l].push_back({id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)});
        }
    }

    const reflx::View macromap = p.structField("player").structField("macromapState");
    auto readU32s = [&macromap](const char* name, std::vector<u32>& out) {
        out.clear();
        for (size_t i = 0, n = macromap.arraySize(name); i < n; i++)
            out.push_back(macromap.keyElement(name, i).value_or(0));
    };

    readU32s("visibleLevelParts", macromap_.visibleLevelParts);
    readU32s("visibleShelter", macromap_.visibleShelter);
    readU32s("visibleSewer", macromap_.visibleSewer);
    readU32s("visibleLinks", macromap_.visibleLinks);
    readU32s("visibleNames", macromap_.visibleNames);
    readU32s("visiblePins", macromap_.visiblePins);
    macromap_.zombiePlayerLevel = i32(macromap.u32Field("zombiePlayerLevel").value_or(0));
    macromap_.objectiveLevel = i32(macromap.u32Field("objectiveLevel").value_or(0));
    macromap_.missionItemsLevel = i32(macromap.u32Field("missionItemsLevel").value_or(0));
    macromap_.currentShelter = i32(macromap.u32Field("currentShelter").value_or(0));
    macromap_.currentLevel = i32(macromap.u32Field("currentLevel").value_or(0));
    shortcuts_.clear();
    const reflx::View shortcuts = p.structField("shortcuts");
    for (size_t i = 0, n = shortcuts.arraySize("unlockedShortcuts"); i < n; i++)
        shortcuts_.push_back(i32(shortcuts.keyElement("unlockedShortcuts", i).value_or(0)));
    ressources_.clear();
    const reflx::View distribution = p.structField("ressourceDistribution");
    deeLettersUnlocked_ = distribution.boolField("deeLettersUnlocked").value_or(false);
    for (size_t i = 0, n = distribution.arraySize("ressourceDistribution"); i < n; i++) {
        const reflx::View r = distribution.element("ressourceDistribution", i);
        ressources_.push_back({i32(r.u32Field("qty").value_or(0)), i32(r.u32Field("ressourceType").value_or(0)),
                               i32(r.u32Field("mapId").value_or(0)), i32(r.u32Field("areaId").value_or(0))});
    }

    scannedHubs_.clear();
    const reflx::View hubStatus = p.structField("HUBStatus");
    for (size_t i = 0, n = hubStatus.arraySize("scannedHub"); i < n; i++)
        scannedHubs_.push_back(i32(hubStatus.keyElement("scannedHub", i).value_or(0)));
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
    quest_.lostItems.clear();
    for (size_t i = 0, n = quest.arraySize("lostItems"); i < n; i++) {
        const reflx::View l = quest.element("lostItems", i);
        QuestItemLost r;
        for (size_t k = 0, kn = l.arraySize("items"); k < kn; k++) {
            const reflx::View q = l.element("items", k);
            r.items.push_back({q.i32Field("type").value_or(-1), q.i32Field("count").value_or(0)});
        }

        r.world = l.structField("world").i32Field("m_value").value_or(0);
        r.position = l.vec3Field("position").value_or(Gear::Vec3{});
        r.id = l.u32Field("id").value_or(0);
        quest_.lostItems.push_back(std::move(r));
    }

    const reflx::View backpack = quest.structField("backPackItem");
    quest_.backpack = {backpack.i32Field("type").value_or(-1), backpack.i32Field("count").value_or(0)};
    worlds_.clear();
    worldNodes_.clear();
    for (size_t i = 0, count = p.arraySize("worlds"); i < count; i++) {
        const reflx::View world = p.element("worlds", i);
        const i32 map = world.structField("mapId").i32Field("m_value").value_or(0);
        if (!map) continue;
        if (const Node* raw = world.rawNode()) worldNodes_[map] = *raw;
        World& w = recordForWrite(worlds_, map);
        for (size_t k = 0, n = world.arraySize("sequencerLDComplete"); k < n; k++) {
            const reflx::View v = world.element("sequencerLDComplete", k);
            const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (!key) continue;
            SequencerRecord r;
            r.complete = v.boolField("complete").value_or(false);
            for (size_t d = 0, dn = v.arraySize("details"); d < dn; d++)
                r.details.push_back(v.byteElement("details", d).value_or(0));
            recordForWrite(w.sequencers, key) = std::move(r);
        }

        for (size_t k = 0, n = world.arraySize("doors"); k < n; k++) {
            const reflx::View v = world.element("doors", k);
            const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (key)
                recordForWrite(w.doors, key) = {i32(v.u32Field("state").value_or(0)),
                                                v.u32Field("unlockedBlockers").value_or(0),
                                                v.i32Field("code").value_or(-1)};
        }

        for (size_t k = 0, n = world.arraySize("spawnerTemplates"); k < n; k++) {
            const reflx::View v = world.element("spawnerTemplates", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.spawners, key) = v.boolField("dontRespawn").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("activatorEvents"); k < n; k++) {
            const reflx::View v = world.element("activatorEvents", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.activators, key) = v.boolField("done").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("ladders"); k < n; k++) {
            const reflx::View v = world.element("ladders", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.ladders, key) = v.boolField("unfold").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("pickableObjects"); k < n; k++) {
            const reflx::View v = world.element("pickableObjects", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.pickups, key) = v.boolField("taken").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("C4Walls"); k < n; k++) {
            const reflx::View v = world.element("C4Walls", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.c4Walls, key) = v.boolField("explosed").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("mountedWeapons"); k < n; k++) {
            const reflx::View v = world.element("mountedWeapons", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.mountedWeapons, key) = v.i32Field("ammoRemaining").value_or(0);
        }

        for (size_t k = 0, n = world.arraySize("hub"); k < n; k++) {
            const reflx::View v = world.element("hub", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.hubs, key) = v.boolField("scanned").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("scannerPickables"); k < n; k++) {
            const reflx::View v = world.element("scannerPickables", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.scanners, key) = v.u32Field("state").value_or(0);
        }

        for (size_t k = 0, n = world.arraySize("hordes"); k < n; k++) {
            const reflx::View v = world.element("hordes", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.hordes, key) = v.u32Field("state").value_or(0);
        }

        for (size_t k = 0, n = world.arraySize("lootInventories"); k < n; k++) {
            const reflx::View v = world.element("lootInventories", k);
            const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (!key) continue;
            std::vector<LootItem>& items = recordForWrite(w.loots, key);
            const reflx::View content = v.structField("inventory");
            for (size_t e = 0, en = content.arraySize("items"); e < en; e++) {
                const reflx::View item = content.element("items", e);
                items.push_back({item.i32Field("type").value_or(-1), item.i32Field("count").value_or(0)});
            }
        }

        for (size_t k = 0, n = world.arraySize("dialogsByMission"); k < n; k++) {
            const reflx::View v = world.element("dialogsByMission", k);
            if (const u32 key = v.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(w.dialogs, key) = v.u32Field("index").value_or(0);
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
                                    o.boolField("active").value_or(false), o.boolField("validated").value_or(false)});
        }

        if (m.id) missions_.push_back(std::move(m));
    }
}

void SaveManager::profileFilesPrepare() {
    treeUpdate();
    profileBuffer_ = g_reflx_IdentifiableServicesInterface->write(profile_, profile_.hash, 1, 0xFF);
    Node info = makeNode("rabbids_save::ProfileInfo", 0x20, 8);
    const reflx::View p = viewOf(profile_);
    const reflx::View player = p.structField("player");
    const reflx::View state = player.structField("state");
    const reflx::View stats = player.structField("stats");

    // [I] T276: 0x101BF100 never initializes ProfileInfo.version on its stack.
    // Use zero for that unused payload field; the STMF header has its traced version 2.
    setU32(info, "version", 0);
    setBool(info, "gameover", p.boolField("gameover").value_or(false));
    setBool(info, "dead", hasHealth_ && health_ == 0.0f);
    setBool(info, "easyMode", casual_);
    setBool(info, "survivorMode", survivorMode_);

    // 0x101BF100: current play time plus the survivor stats' combined time, score and deaths.
    setF32(info, "playTime", state.f32Field("playTime").value_or(0) + stats.f32Field("combinedPlayTime").value_or(0));
    setU32(info, "score", state.structField("score").u32Field("currentScore").value_or(0));
    setU32(info, "head", state.structField("character").u32Field("name").value_or(0));
    setU32(info, "deaths", stats.u32Field("deaths").value_or(0));

    // 0x103019D0 provides local time; 0x101BF100 retains year, month, day, hour, min, sec.
    const std::time_t now = std::time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    Node& date = objectField(info, "dateAndTime", "rabbids_save::DateAndTime");
    setU32(date, "year", local.tm_year + 1900);
    setU32(date, "month", local.tm_mon + 1);
    setU32(date, "day", local.tm_mday);
    setU32(date, "hour", local.tm_hour);
    setU32(date, "min", local.tm_min);
    setU32(date, "sec", local.tm_sec);

    // 0x101BF100: visitedLevelParts (+0x30), a bit per set entry of the macro map's record's
    // visibleLevelParts (SM+0xCCC, its count +0xCD0). Head above is the DNA's name index (SM+0xB04).
    u32 visited = 0;
    for (size_t i = 0; i < macromap_.visibleLevelParts.size(); i++)
        if (macromap_.visibleLevelParts[i] != 0) visited |= 1u << (i & 31);
    setU32(info, "visitedLevelParts", visited);
    infoBuffer_ = g_reflx_IdentifiableServicesInterface->write(info, info.hash, 1, 0xFF);
}

}  // namespace Rabbids
