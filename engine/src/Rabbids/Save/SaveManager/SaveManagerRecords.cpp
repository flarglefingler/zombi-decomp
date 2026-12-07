// SaveManagerRecords (source): the save manager's two-way copy between its in-memory state and the reflected profile
// tree (SaveManager.h). treeUpdate writes the state (the player's inventory, the quest items, the game manual's and the
// notebook's pages, the macro map, the shortcuts, the resources, the worlds' records and the missions) into the nodes
// before a save; treeRead reads them back after a load or a rebirth; profileFilesPrepare serializes the profile and the
// slot's ProfileInfo for the files. treeUpdate and treeRead are ours (not DLL functions) and stay whole: each part of
// the tree is a paragraph with a comment, in the order of the tree's fields.
// Was: SaveManagerRecords.cpp (the tree part of the old save manager source)
// Specified by: docs/formats/reflection.md (the record nodes), docs/gameplay/loot.md, docs/gameplay/notebook.md,
// docs/gameplay/game_manual.md, docs/gameplay/quest_items.md.

#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Save/SaveManager/SaveRecordNodes.h"

#include <ctime>
#include "Gear/Core/Portable.h"
#include "Gear/Types.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

namespace Rabbids {

using namespace save_detail;

namespace {

// Sizes of the packed values (bytes, bits), as SaveRecordNodes.cpp writes its packed arrays
constexpr u32 kWordBytes = 4;
constexpr u32 kBitsPerByte = 8;

// A saved list of pages: the manual's five lists and the notebook's six (SaveManager::PageLists)
constexpr size_t kGameManualListCount = 5;
constexpr size_t kNotebookListCount = 6;

// [I] The hotkeys' value when the saved layout has none: the layout's own default (AppInventory.h), every hotkey
// unassigned
constexpr u32 kHotkeysUnsaved = 0xFFFFFFFF;

// [I] What the DLL asks of the identifiable-services writer (IdentifiableServicesInterface::write) for the profile and
// the slot's info: the stream kind (0x101B7820's save kind) and the field mask (all fields)
constexpr u32 kSaveStreamKind = 1;
constexpr u8 kSaveStreamAllFields = 0xFF;

// ProfileInfo's date, from the C time (0x103019D0): tm_year counts from 1900
constexpr int kTmYearBase = 1900;

// visitedLevelParts (0x101BF100) has a bit per level part: the entry's place in the u32 is its index mod 32
constexpr size_t kBitIndexMask = 31;
}  // namespace

void SaveManager::treeUpdate() {
    Node& player = objectField(profile_, "player", SaveClass::kPlayer);
    Node& state = objectField(player, "state", SaveClass::kPlayerState);
    if (hasHealth_) setF32(state, "health", health_);
    if (resumeWog_) setKey(state, "loadedWog", resumeWog_);
    if (resumeMapId_) setI32(objectField(state, "loadedMapId", SaveClass::kEnumRef), "m_value", resumeMapId_);

    // The inventory: nb_slot, nb_holster, the hotkeys and the items over the layout's own first item
    Node& layout = objectField(state, "inventoryLayout", "rabbids_save::InventoryLayout");
    setU32(layout, "nb_slot", u32(inventory_.nbSlot));
    setU32(layout, "nb_holster", u32(inventory_.nbHolster));
    setU32(layout, "hotkeyAssignments", inventory_.hotkeys);
    Node templateItem = makeNode("rabbids_save::InventoryLayoutItem", NodeType::kStruct, NodeFlag::kField);
    if (Node* old = find(layout, "items"); old && !old->children.empty()) templateItem = old->children.front();
    Node& items = array(layout, "items");
    for (const auto& item : inventory_.items) {
        Node itemNode = templateItem;
        setI32(itemNode, "type", item.type);
        setI32(itemNode, "count", item.count);
        setI32(itemNode, "countMax", item.countMax);
        items.children.push_back(std::move(itemNode));
    }

    setI32(objectField(state, "inventoryState", "rabbids_save::PlayerInventoryState"), "currentItem",
           inventory_.currentItem);
    if (const PlayerManager* playerManager = PlayerManager::instance()) usedCharacters_ = playerManager->survivorUsed();
    if (!usedCharacters_.empty()) {
        charactersSet(profile_, usedCharacters_);
    }

    // 0x101B6F20: QuestItemsState's items, missionItems (QuestItem arrays), lostItems (QuestItemLost)
    // and backPackItem
    Node& quest = objectField(player, "questItemsState", "rabbids_save::QuestItemsState");
    auto putQuestArray = [&](const char* name, const std::vector<QuestItem>& values) {
        Node& questArray = array(quest, name);
        for (const QuestItem& item : values) {
            Node itemNode = makeNode(SaveClass::kQuestItem, NodeType::kStruct, NodeFlag::kField);
            setI32(itemNode, "type", item.type);
            setU32(itemNode, "count", u32(item.count));
            questArray.children.push_back(std::move(itemNode));
        }
    };

    putQuestArray("items", quest_.items);
    putQuestArray("missionItems", quest_.missionItems);

    // rabbids_save::QuestItemLost (0x101B6E10): items (QuestItems), world (data::EnumRef), position
    // (a vec3), id (a u32)
    Node& lost = array(quest, "lostItems");
    for (const QuestItemLost& lostRecord : quest_.lostItems) {
        Node lostNode = makeNode("rabbids_save::QuestItemLost", NodeType::kStruct, NodeFlag::kField);
        Node& lostItems = array(lostNode, "items");
        for (const QuestItem& item : lostRecord.items) {
            Node itemNode = makeNode(SaveClass::kQuestItem, NodeType::kStruct, NodeFlag::kField);
            setI32(itemNode, "type", item.type);
            setU32(itemNode, "count", u32(item.count));
            lostItems.children.push_back(std::move(itemNode));
        }

        setI32(objectField(lostNode, "world", SaveClass::kEnumRef), "m_value", lostRecord.world);
        setVec3(lostNode, "position", lostRecord.position);
        setU32(lostNode, "id", lostRecord.id);
        lost.children.push_back(std::move(lostNode));
    }

    Node& backpack = objectField(quest, "backPackItem", SaveClass::kQuestItem);
    setI32(backpack, "type", quest_.backpack.type);
    setU32(backpack, "count", u32(quest_.backpack.count));
    setI32(player, "DRC_Level", drcLevel_);  // 0x101C4160's field at +0x23C (type 5)

    // Profile +0x2BC (0x101C6930): rabbids_save::GameManual's five lists of rabbids_save::PageGameManual
    // (0x101C6E50: m_PageId, a data::EnumRef, +0; m_Pageacquired, a bool, +8)
    static constexpr const char* kGameManualListNames[kGameManualListCount] = {
        "m_controlList", "m_survivalRulesList", "m_prepperPadList", "m_backpackList", "m_safehouseList"};
    Node& gameManual = objectField(profile_, "gamemanual", "rabbids_save::GameManual");

    for (size_t l = 0; l < kGameManualListCount; l++) {
        Node& list = array(gameManual, kGameManualListNames[l]);
        for (const auto& page : gameManual_[l]) {
            Node pageNode = makeNode("rabbids_save::PageGameManual", NodeType::kStruct, NodeFlag::kField);
            Node& id = objectField(pageNode, "m_PageId", SaveClass::kEnumRef);
            setI32(id, "m_value", page.first);
            setKey(id, "m_enumKey", page.second);
            setBool(pageNode, "m_Pageacquired", true);
            list.children.push_back(std::move(pageNode));
        }
    }

    // Profile +0x30C (0x101C6C00): rabbids_save::Notebook's six lists of rabbids_save::PageNotebook
    // (0x101C6F00: m_PageId, a data::EnumRef, +0; m_Pageacquired, a bool, +8)
    static constexpr const char* kNotebookListNames[kNotebookListCount] = {"m_letterDeeList",     "m_newspapersList",
                                                                           "m_queenLettersList",  "m_prophecyNotesList",
                                                                           "m_survivorNotesList", "m_variousItemsList"};
    Node& notebook = objectField(profile_, "notebook", "rabbids_save::Notebook");

    for (size_t l = 0; l < kNotebookListCount; l++) {
        Node& list = array(notebook, kNotebookListNames[l]);
        for (const auto& page : notebook_[l]) {
            Node pageNode = makeNode("rabbids_save::PageNotebook", NodeType::kStruct, NodeFlag::kField);
            Node& id = objectField(pageNode, "m_PageId", SaveClass::kEnumRef);
            setI32(id, "m_value", page.first);
            setKey(id, "m_enumKey", page.second);
            setBool(pageNode, "m_Pageacquired", true);
            list.children.push_back(std::move(pageNode));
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
    Node& unlocked = field(objectField(profile_, "shortcuts", "rabbids_save::Shortcuts"), "unlockedShortcuts",
                           NodeType::kI32, NodeFlag::kArrayField);
    unlocked.flags |= NodeFlag::kArray;
    unlocked.arrayHeader[ArrayHeader::kMarkerIndex] = ArrayHeader::kShippedMarker;
    i32sSet(unlocked, shortcuts_);

    // Profile +0x298 (0x101C7840): rabbids_save::RessourceDistribution's ressourceDistribution, each a
    // rabbids_save::Ressource (0x101C7730: qty +0, ressourceType +4, mapId +8, areaId +0xC, u32s);
    // deeLettersUnlocked (+0x10) is the CCTV filter unlocked by Exec_CCTV_UnlockDeeLetters.
    Node& distribution = objectField(profile_, "ressourceDistribution", "rabbids_save::RessourceDistribution");
    setBool(distribution, "deeLettersUnlocked", deeLettersUnlocked_);
    Node& ressources = array(distribution, "ressourceDistribution");
    for (const Ressource& ressource : ressources_) {
        Node ressourceNode = makeNode("rabbids_save::Ressource", NodeType::kStruct, NodeFlag::kField);
        setU32(ressourceNode, "qty", u32(ressource.qty));
        setU32(ressourceNode, "ressourceType", u32(ressource.type));
        setU32(ressourceNode, "mapId", u32(ressource.mapId));
        setU32(ressourceNode, "areaId", u32(ressource.area));
        ressources.children.push_back(std::move(ressourceNode));
    }

    // Profile +0x2AC (0x101C78F0): rabbids_save::ScannedHUB's scannedHub, packed i32s (0x101C5D10)
    Node& hubs = field(objectField(profile_, "HUBStatus", "rabbids_save::ScannedHUB"), "scannedHub", NodeType::kI32,
                       NodeFlag::kArrayField);
    hubs.flags |= NodeFlag::kArray;
    hubs.arrayHeader[ArrayHeader::kMarkerIndex] = ArrayHeader::kShippedMarker;
    hubs.children.clear();
    hubs.elementSize = kWordBytes;
    hubs.elements.clear();
    hubs.value.clear();
    for (size_t i = 0; i < scannedHubs_.size(); i++) {
        hubs.elements.push_back(i * kWordBytes);
        for (u32 b = 0; b < kWordBytes; b++) hubs.value.push_back(u8(u32(scannedHubs_[i]) >> (kBitsPerByte * b)));
    }

    // The worlds: each over the node it was read from (its unread fields survive), with its records' lists
    Node& worlds = array(profile_, "worlds");
    for (const auto& [mapId, record] : worlds_) {
        Node worldNode = worldNodes_.contains(mapId)
                             ? worldNodes_.at(mapId)
                             : makeNode("rabbids_save::World", NodeType::kStruct, NodeFlag::kField);

        setI32(objectField(worldNode, "mapId", SaveClass::kEnumRef), "m_value", mapId);
        Node& sequences = array(worldNode, "sequencerLDComplete");
        for (const auto& [key, value] : record.sequencers) sequences.children.push_back(sequenceNode(key, value));
        Node& doors = array(worldNode, "doors");
        for (const auto& [key, value] : record.doors) doors.children.push_back(doorNode(key, value));
        Node& spawners = array(worldNode, "spawnerTemplates");
        for (const auto& [key, value] : record.spawners)
            spawners.children.push_back(flagNode("rabbids_save::SpawnerTemplate", key, "dontRespawn", value));

        // 0x101CA380: rabbids_save::ActivatorEvent is {aiRef, done}; the
        // list lives at rabbids_save::World+0x48 (0x101CAD00).
        Node& activators = array(worldNode, "activatorEvents");
        for (const auto& [key, done] : record.activators)
            activators.children.push_back(flagNode("rabbids_save::ActivatorEvent", key, "done", done));
        Node& ladders = array(worldNode, "ladders");
        for (const auto& [key, value] : record.ladders)
            ladders.children.push_back(flagNode("rabbids_save::Ladder", key, "unfold", value));
        Node& pickups = array(worldNode, "pickableObjects");
        for (const auto& [key, value] : record.pickups)
            pickups.children.push_back(flagNode("rabbids_save::PickableObject", key, "taken", value));

        // rabbids_save::LootInventory (0x101CA8B0: aiRef +0, inventory +4) and
        // rabbids_save::DialogByMission (0x101CA4E0: aiRef +0, index +4, a u32)
        Node& walls = array(worldNode, "C4Walls");
        for (const auto& [key, exploded] : record.c4Walls)
            walls.children.push_back(flagNode("rabbids_save::C4Wall", key, "explosed", exploded));
        Node& mountedWeapons = array(worldNode, "mountedWeapons");
        for (const auto& [key, ammunition] : record.mountedWeapons) {
            Node weaponNode = makeNode("rabbids_save::SaveMountedWeapon", NodeType::kStruct, NodeFlag::kField);
            setKey(objectField(weaponNode, "aiRef", SaveClass::kAiModelRef), "ownerKey", key);
            setI32(weaponNode, "ammoRemaining", ammunition);
            mountedWeapons.children.push_back(std::move(weaponNode));
        }

        Node& hubRecords = array(worldNode, "hub");
        for (const auto& [key, scanned] : record.hubs)
            hubRecords.children.push_back(flagNode("rabbids_save::HUB_CCTV", key, "scanned", scanned));
        Node& scanners = array(worldNode, "scannerPickables");
        for (const auto& [key, scannerState] : record.scanners) {
            Node scannerNode = makeNode("rabbids_save::ScannerPickable", NodeType::kStruct, NodeFlag::kField);
            setKey(objectField(scannerNode, "aiRef", SaveClass::kAiModelRef), "ownerKey", key);
            setU32(scannerNode, "state", scannerState);
            scanners.children.push_back(std::move(scannerNode));
        }

        Node& hordes = array(worldNode, "hordes");
        for (const auto& [key, waves] : record.hordes) {
            Node hordeNode = makeNode("rabbids_save::Horde", NodeType::kStruct, NodeFlag::kField);
            setKey(objectField(hordeNode, "aiRef", SaveClass::kAiModelRef), "ownerKey", key);
            setU32(hordeNode, "state", waves);
            hordes.children.push_back(std::move(hordeNode));
        }

        Node& loots = array(worldNode, "lootInventories");
        for (const auto& [key, lootItems] : record.loots) {
            Node lootNode = makeNode("rabbids_save::LootInventory", NodeType::kStruct, NodeFlag::kField);
            setKey(objectField(lootNode, "aiRef", SaveClass::kAiModelRef), "ownerKey", key);
            Node& list = array(objectField(lootNode, "inventory", SaveClass::kInventoryContent), "items");
            for (const LootItem& item : lootItems) {
                Node itemNode = makeNode(SaveClass::kItem, NodeType::kStruct, NodeFlag::kField);
                setI32(itemNode, "type", item.type);
                setU32(itemNode, "count", u32(item.count));
                list.children.push_back(std::move(itemNode));
            }

            loots.children.push_back(std::move(lootNode));
        }

        Node& dialogs = array(worldNode, "dialogsByMission");
        for (const auto& [key, index] : record.dialogs) {
            Node dialogNode = makeNode("rabbids_save::DialogByMission", NodeType::kStruct, NodeFlag::kField);
            setKey(objectField(dialogNode, "aiRef", SaveClass::kAiModelRef), "ownerKey", key);
            setU32(dialogNode, "index", index);
            dialogs.children.push_back(std::move(dialogNode));
        }

        worlds.children.push_back(std::move(worldNode));
    }

    // The missions and their objectives
    Node& missions = array(objectField(profile_, "missionProgression", "rabbids_save::MissionProgression"), "missions");
    for (const auto& mission : missions_) {
        Node missionNode = makeNode("rabbids_save::Mission", NodeType::kStruct, NodeFlag::kField);
        setI32(objectField(missionNode, "missionId", SaveClass::kEnumRef), "m_value", mission.id);
        setBool(missionNode, "active", mission.active);
        setBool(missionNode, "validated", mission.validated);
        Node& objectives = array(missionNode, "objectives");
        for (const auto& objective : mission.objectives) {
            Node objectiveNode = makeNode("rabbids_save::Objective", NodeType::kStruct, NodeFlag::kField);
            setI32(objectField(objectiveNode, "objectiveId", SaveClass::kEnumRef), "m_value", objective.id);
            setBool(objectiveNode, "active", objective.active);
            setBool(objectiveNode, "validated", objective.validated);
            objectives.children.push_back(std::move(objectiveNode));
        }

        missions.children.push_back(std::move(missionNode));
    }
}

void SaveManager::treeRead() {
    const reflx::View savedProfile = viewOf(profile_);
    casual_ = savedProfile.boolField("easyMode").value_or(false);
    survivorMode_ = savedProfile.boolField("survivorMode").value_or(false);
    const reflx::View state = savedProfile.structField("player").structField("state");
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

    // The inventory
    const reflx::View layout = state.structField("inventoryLayout");
    inventory_.nbSlot = layout.i32Field("nb_slot").value_or(0);
    inventory_.nbHolster = layout.i32Field("nb_holster").value_or(0);
    inventory_.hotkeys = layout.u32Field("hotkeyAssignments").value_or(kHotkeysUnsaved);
    inventory_.items.clear();
    for (size_t i = 0, n = layout.arraySize("items"); i < n; i++) {
        const reflx::View item = layout.element("items", i);
        inventory_.items.push_back({item.i32Field("type").value_or(-1), item.i32Field("count").value_or(0),
                                    item.i32Field("countMax").value_or(0)});
    }

    inventory_.currentItem = state.structField("inventoryState").i32Field("currentItem").value_or(-1);
    usedCharacters_.clear();
    const reflx::View savedCharacters = savedProfile.structField("playerManager");
    for (size_t i = 0, n = savedCharacters.arraySize("characters"); i < n; i++)
        usedCharacters_.push_back(savedCharacters.element("characters", i).boolField("seen").value_or(false));

    // The last zombie
    lastZombie_ = {};
    const reflx::View zombie = savedProfile.structField("player").structField("lastZombie");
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

    // The pad's level, the manual's and the notebook's pages
    drcLevel_ = savedProfile.structField("player").i32Field("DRC_Level").value_or(0);
    static constexpr const char* kGameManualListNames[kGameManualListCount] = {
        "m_controlList", "m_survivalRulesList", "m_prepperPadList", "m_backpackList", "m_safehouseList"};
    const reflx::View gameManual = savedProfile.structField("gamemanual");

    for (size_t l = 0; l < kGameManualListCount; l++) {
        gameManual_[l].clear();
        for (size_t i = 0, n = gameManual.arraySize(kGameManualListNames[l]); i < n; i++) {
            const reflx::View id = gameManual.element(kGameManualListNames[l], i).structField("m_PageId");
            gameManual_[l].push_back({id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)});
        }
    }

    static constexpr const char* kNotebookListNames[kNotebookListCount] = {"m_letterDeeList",     "m_newspapersList",
                                                                           "m_queenLettersList",  "m_prophecyNotesList",
                                                                           "m_survivorNotesList", "m_variousItemsList"};
    const reflx::View notebook = savedProfile.structField("notebook");

    for (size_t l = 0; l < kNotebookListCount; l++) {
        notebook_[l].clear();
        for (size_t i = 0, n = notebook.arraySize(kNotebookListNames[l]); i < n; i++) {
            const reflx::View id = notebook.element(kNotebookListNames[l], i).structField("m_PageId");
            notebook_[l].push_back({id.i32Field("m_value").value_or(0), id.u32Field("m_enumKey").value_or(0)});
        }
    }

    // The macro map's record
    const reflx::View macromap = savedProfile.structField("player").structField("macromapState");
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

    // The shortcuts, the resources and the scanned hubs
    shortcuts_.clear();
    const reflx::View shortcuts = savedProfile.structField("shortcuts");
    for (size_t i = 0, n = shortcuts.arraySize("unlockedShortcuts"); i < n; i++)
        shortcuts_.push_back(i32(shortcuts.keyElement("unlockedShortcuts", i).value_or(0)));
    ressources_.clear();
    const reflx::View distribution = savedProfile.structField("ressourceDistribution");
    deeLettersUnlocked_ = distribution.boolField("deeLettersUnlocked").value_or(false);
    for (size_t i = 0, n = distribution.arraySize("ressourceDistribution"); i < n; i++) {
        const reflx::View ressource = distribution.element("ressourceDistribution", i);
        ressources_.push_back(
            {i32(ressource.u32Field("qty").value_or(0)), i32(ressource.u32Field("ressourceType").value_or(0)),
             i32(ressource.u32Field("mapId").value_or(0)), i32(ressource.u32Field("areaId").value_or(0))});
    }

    scannedHubs_.clear();
    const reflx::View hubStatus = savedProfile.structField("HUBStatus");
    for (size_t i = 0, n = hubStatus.arraySize("scannedHub"); i < n; i++)
        scannedHubs_.push_back(i32(hubStatus.keyElement("scannedHub", i).value_or(0)));

    // The quest items, the lost items and the backpack
    const reflx::View quest = savedProfile.structField("player").structField("questItemsState");
    auto readQuestArray = [&](const char* name, std::vector<QuestItem>& out) {
        out.clear();
        for (size_t i = 0, n = quest.arraySize(name); i < n; i++) {
            const reflx::View item = quest.element(name, i);
            out.push_back({item.i32Field("type").value_or(-1), item.i32Field("count").value_or(0)});
        }
    };

    readQuestArray("items", quest_.items);
    readQuestArray("missionItems", quest_.missionItems);
    quest_.lostItems.clear();
    for (size_t i = 0, n = quest.arraySize("lostItems"); i < n; i++) {
        const reflx::View lostNode = quest.element("lostItems", i);
        QuestItemLost lostRecord;
        for (size_t k = 0, kn = lostNode.arraySize("items"); k < kn; k++) {
            const reflx::View item = lostNode.element("items", k);
            lostRecord.items.push_back({item.i32Field("type").value_or(-1), item.i32Field("count").value_or(0)});
        }

        lostRecord.world = lostNode.structField("world").i32Field("m_value").value_or(0);
        lostRecord.position = lostNode.vec3Field("position").value_or(Gear::Vec3{});
        lostRecord.id = lostNode.u32Field("id").value_or(0);
        quest_.lostItems.push_back(std::move(lostRecord));
    }

    const reflx::View backpack = quest.structField("backPackItem");
    quest_.backpack = {backpack.i32Field("type").value_or(-1), backpack.i32Field("count").value_or(0)};

    // The worlds: each map's node is kept, and the records of its lists are read in the order of the tree
    worlds_.clear();
    worldNodes_.clear();
    for (size_t i = 0, count = savedProfile.arraySize("worlds"); i < count; i++) {
        const reflx::View world = savedProfile.element("worlds", i);
        const i32 map = world.structField("mapId").i32Field("m_value").value_or(0);
        if (!map) continue;
        if (const Node* raw = world.rawNode()) worldNodes_[map] = *raw;
        World& worldRecord = recordForWrite(worlds_, map);
        for (size_t k = 0, n = world.arraySize("sequencerLDComplete"); k < n; k++) {
            const reflx::View sequencerNode = world.element("sequencerLDComplete", k);
            const u32 key = sequencerNode.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (!key) continue;
            SequencerRecord sequencer;
            sequencer.complete = sequencerNode.boolField("complete").value_or(false);
            for (size_t d = 0, dn = sequencerNode.arraySize("details"); d < dn; d++)
                sequencer.details.push_back(sequencerNode.byteElement("details", d).value_or(0));
            recordForWrite(worldRecord.sequencers, key) = std::move(sequencer);
        }

        for (size_t k = 0, n = world.arraySize("doors"); k < n; k++) {
            const reflx::View doorNode = world.element("doors", k);
            const u32 key = doorNode.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (key)
                recordForWrite(worldRecord.doors, key) = {i32(doorNode.u32Field("state").value_or(0)),
                                                          doorNode.u32Field("unlockedBlockers").value_or(0),
                                                          doorNode.i32Field("code").value_or(-1)};
        }

        for (size_t k = 0, n = world.arraySize("spawnerTemplates"); k < n; k++) {
            const reflx::View spawnerNode = world.element("spawnerTemplates", k);
            if (const u32 key = spawnerNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.spawners, key) = spawnerNode.boolField("dontRespawn").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("activatorEvents"); k < n; k++) {
            const reflx::View activatorNode = world.element("activatorEvents", k);
            if (const u32 key = activatorNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.activators, key) = activatorNode.boolField("done").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("ladders"); k < n; k++) {
            const reflx::View ladderNode = world.element("ladders", k);
            if (const u32 key = ladderNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.ladders, key) = ladderNode.boolField("unfold").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("pickableObjects"); k < n; k++) {
            const reflx::View pickupNode = world.element("pickableObjects", k);
            if (const u32 key = pickupNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.pickups, key) = pickupNode.boolField("taken").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("C4Walls"); k < n; k++) {
            const reflx::View wallNode = world.element("C4Walls", k);
            if (const u32 key = wallNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.c4Walls, key) = wallNode.boolField("explosed").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("mountedWeapons"); k < n; k++) {
            const reflx::View weaponNode = world.element("mountedWeapons", k);
            if (const u32 key = weaponNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.mountedWeapons, key) = weaponNode.i32Field("ammoRemaining").value_or(0);
        }

        for (size_t k = 0, n = world.arraySize("hub"); k < n; k++) {
            const reflx::View hubNode = world.element("hub", k);
            if (const u32 key = hubNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.hubs, key) = hubNode.boolField("scanned").value_or(false);
        }

        for (size_t k = 0, n = world.arraySize("scannerPickables"); k < n; k++) {
            const reflx::View scannerNode = world.element("scannerPickables", k);
            if (const u32 key = scannerNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.scanners, key) = scannerNode.u32Field("state").value_or(0);
        }

        for (size_t k = 0, n = world.arraySize("hordes"); k < n; k++) {
            const reflx::View hordeNode = world.element("hordes", k);
            if (const u32 key = hordeNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.hordes, key) = hordeNode.u32Field("state").value_or(0);
        }

        for (size_t k = 0, n = world.arraySize("lootInventories"); k < n; k++) {
            const reflx::View lootNode = world.element("lootInventories", k);
            const u32 key = lootNode.structField("aiRef").u32Field("ownerKey").value_or(0);
            if (!key) continue;
            std::vector<LootItem>& lootItems = recordForWrite(worldRecord.loots, key);
            const reflx::View content = lootNode.structField("inventory");
            for (size_t e = 0, en = content.arraySize("items"); e < en; e++) {
                const reflx::View item = content.element("items", e);
                lootItems.push_back({item.i32Field("type").value_or(-1), item.i32Field("count").value_or(0)});
            }
        }

        for (size_t k = 0, n = world.arraySize("dialogsByMission"); k < n; k++) {
            const reflx::View dialogNode = world.element("dialogsByMission", k);
            if (const u32 key = dialogNode.structField("aiRef").u32Field("ownerKey").value_or(0))
                recordForWrite(worldRecord.dialogs, key) = dialogNode.u32Field("index").value_or(0);
        }
    }

    // The missions and their objectives (a mission without an id is dropped)
    missions_.clear();
    const reflx::View savedMissions = savedProfile.structField("missionProgression");
    for (size_t i = 0, n = savedMissions.arraySize("missions"); i < n; i++) {
        const reflx::View missionNode = savedMissions.element("missions", i);
        MissionManager::SaveMission mission;
        mission.id = missionNode.structField("missionId").i32Field("m_value").value_or(0);
        mission.active = missionNode.boolField("active").value_or(false);
        mission.validated = missionNode.boolField("validated").value_or(false);
        for (size_t k = 0, on = missionNode.arraySize("objectives"); k < on; k++) {
            const reflx::View objective = missionNode.element("objectives", k);
            mission.objectives.push_back({objective.structField("objectiveId").i32Field("m_value").value_or(0),
                                          objective.boolField("active").value_or(false),
                                          objective.boolField("validated").value_or(false)});
        }

        if (mission.id) missions_.push_back(std::move(mission));
    }
}

void SaveManager::profileFilesPrepare() {
    treeUpdate();
    profileBuffer_ =
        g_reflx_IdentifiableServicesInterface->write(profile_, profile_.hash, kSaveStreamKind, kSaveStreamAllFields);
    Node info = makeNode("rabbids_save::ProfileInfo", NodeType::kStruct, NodeFlag::kRootClass);
    const reflx::View savedProfile = viewOf(profile_);
    const reflx::View player = savedProfile.structField("player");
    const reflx::View state = player.structField("state");
    const reflx::View stats = player.structField("stats");

    // [I] T276: 0x101BF100 never initializes ProfileInfo.version on its stack.
    // Use zero for that unused payload field; the STMF header has its traced version 2.
    setU32(info, "version", 0);
    setBool(info, "gameover", savedProfile.boolField("gameover").value_or(false));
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
    Gear::localTimeOf(now, local);
    Node& date = objectField(info, "dateAndTime", "rabbids_save::DateAndTime");
    setU32(date, "year", local.tm_year + kTmYearBase);
    setU32(date, "month", local.tm_mon + 1);
    setU32(date, "day", local.tm_mday);
    setU32(date, "hour", local.tm_hour);
    setU32(date, "min", local.tm_min);
    setU32(date, "sec", local.tm_sec);

    // 0x101BF100: visitedLevelParts (+0x30), a bit per set entry of the macro map's record's
    // visibleLevelParts (SM+0xCCC, its count +0xCD0). Head above is the DNA's name index (SM+0xB04).
    u32 visited = 0;
    for (size_t i = 0; i < macromap_.visibleLevelParts.size(); i++)
        if (macromap_.visibleLevelParts[i] != 0) visited |= 1u << (i & kBitIndexMask);
    setU32(info, "visitedLevelParts", visited);
    infoBuffer_ = g_reflx_IdentifiableServicesInterface->write(info, info.hash, kSaveStreamKind, kSaveStreamAllFields);
}

}  // namespace Rabbids
