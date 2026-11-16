#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Save/SaveManager/save_record_nodes.h"

#include <algorithm>
#include <cstdio>
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/GamePad/app_quest_items.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/achievement_manager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/tutorial_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

using namespace save_detail;

void SaveManager::tutorialsCapture() {
    // 0x101C0200. Registration 0x101C7AB0: Tutorials.content, Tutorial {tutorialId, count}.
    const TutorialManager* manager = TutorialManager::instance();
    if (!manager) return;
    Node& records = array(objectField(profile_, "tutorials", "rabbids_save::Tutorials"), "content");
    for (const TutorialManager::Record& record : manager->capture()) {
        Node node = makeNode("rabbids_save::Tutorial", 0x20, 4);
        Node& id = objectField(node, "tutorialId", "data::EnumRef");
        setI32(id, "m_value", record.id);
        put32(field(id, "m_enumKey", 0x27), record.enumKey);
        field(node, "count", 2).value = {record.triggered};
        records.children.push_back(std::move(node));
    }
}

void SaveManager::tutorialsRestore() {
    // 0x101BE730: init restores the saved counts; template 3/4 are ignored by the manager.
    TutorialManager* manager = TutorialManager::instance();
    if (!manager) return;
    std::vector<TutorialManager::Record> records;
    const reflx::View saved = viewOf(profile_).structField("tutorials");
    for (size_t i = 0, n = saved.arraySize("content"); i < n; ++i) {
        const reflx::View record = saved.element("content", i);
        const reflx::View id = record.structField("tutorialId");
        records.push_back({id.i32Field("m_value").value_or(0), u8(record.u32Field("count").value_or(0)),
                           id.u32Field("m_enumKey").value_or(0)});
    }

    manager->restore(records);
}

void SaveManager::snapshot() {
    // 0x101C0020 -> 0x101BFD50: the live player, inventory and world records into the current
    // in-memory profile. Area changes call this without a disk save.
    if (!hasProfile_) return;
    if (const PlayerManager* pm = PlayerManager::instance()) {
        if (const PlayableActor* actor = pm->actor()) {
            // 0x101BFD50 copies the live slot's +0x450, +0x448 and +0x458
            // into the reflected player state before rebirth replaces it.
            if (const Player* slot = pm->player(0)) {
                Node& state = objectField(objectField(profile_, "player", "rabbids_save::Player"), "state",
                                          "rabbids_save::PlayerState");
                setU32(state, "kills", slot->kills);
                setF32(state, "playTime", f32(slot->playTime));

                // 0x1019AA90 (into +0xBB0): the six handling categories' kills as the state's xp
                // (rabbids_save::PlayerXP +0xB0: weaponsXP, packed u32s, 0x101C36F0)
                Node& weaponsXp = field(objectField(state, "xp", "rabbids_save::PlayerXP"), "weaponsXP", 6, 0x14);
                weaponsXp.flags |= 0x10;
                weaponsXp.arrayHeader[8] = 1;
                weaponsXp.children.clear();
                weaponsXp.elementSize = 4;
                weaponsXp.elements.clear();
                weaponsXp.value.clear();
                for (size_t i = 0; i < slot->weaponXp.size(); i++) {
                    weaponsXp.elements.push_back(i * 4);
                    for (u32 b = 0; b < 4; b++) weaponsXp.value.push_back(u8(u32(slot->weaponXp[i]) >> (8 * b)));
                }

                setU32(objectField(state, "score", "rabbids_save::PlayerScore"), "currentScore", slot->score);

                // 0x1019A5C0 (into +0xC08): the items seen and the weapons' perks as the player's
                // weaponProgression (rabbids_save::WeaponProgression +0x108: weapons, each a
                // rabbids_save::WeaponState {weaponType, known, perks [{perkType, active}]})
                Node& progression = objectField(objectField(profile_, "player", "rabbids_save::Player"),
                                                "weaponProgression", "rabbids_save::WeaponProgression");
                Node& weapons = array(progression, "weapons");

                for (const Player::WeaponState& w : slot->weaponProgressionCapture()) {
                    Node n = makeNode("rabbids_save::WeaponState", 0x20, 4);
                    setI32(n, "weaponType", w.type);
                    setBool(n, "known", w.known);
                    Node& perks = array(n, "perks");
                    for (const auto& perk : w.perks) {
                        Node e = makeNode("rabbids_save::WeaponPerkState", 0x20, 4);
                        setI32(e, "perkType", perk.first);
                        setBool(e, "active", perk.second);
                        perks.children.push_back(std::move(e));
                    }

                    weapons.children.push_back(std::move(n));
                }
            }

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

            // 0x101BFD50, with the DRC manager after the inventory's and the quest items': the macro
            // map's state into +0xCC8 (0x102AAE70 -> 0x101BFC00 -> 0x10214E90)
            if (const DRCManager* drc = DRCManager::instance())
                if (const APPMacroMap* map = drc->macroMap()) map->stateRecord(macromap_);
        }
    }

    // 0x101BFD50's end, with the game player whether or not it has an actor: the pad's level
    // (0x1019A920 into +0xD3C)
    if (const PlayerManager* pm = PlayerManager::instance())
        if (const Player* slot = pm->player(0)) drcLevel_ = slot->drcLevel;

    // With the game manager, its discovered shortcuts into +0xD50 (0x101B34A0)
    if (const GameManager* gm = GameManager::instance()) shortcuts_ = gm->shortcutsRecord();
    if (const MissionManager* mm = MissionManager::instance(); mm && !mm->captureBlocked())
        missions_ = mm->saveCapture();
    ressourcesCapture();  // 0x102C5C90 (+0xD90)
    questCapture();

    // 0x101C0020: the achievement mask requires the active player and its actor.
    if (const PlayerManager* pm = PlayerManager::instance(); pm && pm->player(0) && pm->actor())
        if (const AchievementManager* manager = AchievementManager::instance())
            setU32(profile_, "achievements", manager->earned());
    treeUpdate();
    note("save: snapshot in memory");
}

void SaveManager::restore() {
    // 0x101BE4F0 -> 0x101BE380: the profile is read before the loading state's set-up creates
    // the actor. Its inventory and health are applied when that new actor is made.
    if (!hasProfile_) return;
    if (PlayerManager* pm = PlayerManager::instance()) {
        pm->inventoryStateSet(&inventory_);
        if (Player* slot = pm->player(0)) slot->dnaSet(characterDna());  // 0x101BE380 -> 0x101BE800
        if (!usedCharacters_.empty()) pm->survivorUsedSet(usedCharacters_);
    }

    // With the game manager, its shortcuts from +0xD50 (0x101B3430)
    if (GameManager* gm = GameManager::instance()) gm->shortcutsRestore(shortcuts_);
    if (AchievementManager* manager = AchievementManager::instance())
        manager->restore(viewOf(profile_).u32Field("achievements").value_or(0));
}

void SaveManager::missionsCapture() {
    // 0x101BFC40 -> 0x102E7850, also called at each mission/objective transition.
    if (const MissionManager* manager = MissionManager::instance(); manager && !manager->captureBlocked())
        missions_ = manager->saveCapture();
}

void SaveManager::missionsRestore() {
    // 0x102E8A60 calls 0x101BE270 at the mission manager's init. The loading state requests
    // WOR_Reinit after 0x101BE4F0, so applying the record here would be erased by its reset.
    if (hasProfile_)
        if (MissionManager* mm = MissionManager::instance()) mm->saveRestore(missions_);
}

void SaveManager::playerApply() {
    if (!hasProfile_) return;
    if (PlayerManager* pm = PlayerManager::instance())
        if (PlayableActor* actor = pm->actor()) {
            // 0x101BE380: the health (+0xB84) only without a new character (+0xB00); the kills,
            // the float play time (double +0x448) and the score (+0x458) always, so a reborn
            // survivor starts from the rebirth state's zeros rather than the dead one's.
            if (!newCharacter_ && hasHealth_) actor->healthSet(health_, false, false);
            const reflx::View state = viewOf(profile_).structField("player").structField("state");
            if (Player* slot = pm->player(0)) {
                // 0x1019A460 (+0xC08): the items seen and the weapons' perks from the player's
                // weaponProgression, before the inventory's load (0x1024A7A0) sees its items
                const reflx::View progression = viewOf(profile_).structField("player").structField("weaponProgression");
                std::vector<Player::WeaponState> states;
                for (size_t i = 0, n = progression.arraySize("weapons"); i < n; i++) {
                    const reflx::View w = progression.element("weapons", i);
                    Player::WeaponState st;
                    st.type = w.i32Field("weaponType").value_or(-1);
                    st.known = w.boolField("known").value_or(false);
                    for (size_t j = 0, m = w.arraySize("perks"); j < m; j++) {
                        const reflx::View e = w.element("perks", j);
                        st.perks.push_back({e.i32Field("perkType").value_or(0), e.boolField("active").value_or(false)});
                    }

                    states.push_back(std::move(st));
                }

                slot->weaponProgressionRestore(states);
                slot->kills = state.u32Field("kills").value_or(0);

                // 0x1019AA30 (+0xBB0): the six categories' kills 0, then the saved ones (six at most)
                slot->weaponXp.fill(0);
                const reflx::View xp = state.structField("xp");
                for (size_t i = 0, n = xp.arraySize("weaponsXP"); i < n && i < 6; i++)
                    slot->weaponXp[i] = i32(xp.keyElement("weaponsXP", i).value_or(0));

                // +0x454: the profile's stats.deaths (+0xBC4)
                slot->deaths =
                    viewOf(profile_).structField("player").structField("stats").u32Field("deaths").value_or(0);
                slot->playTime = state.f32Field("playTime").value_or(0);
                slot->score = state.structField("score").u32Field("currentScore").value_or(0);

                // 0x1019A420: the pad's level as saved, stored directly (not 0x1019A820, so the
                // quest items' pad keeps its own count)
                slot->drcLevel = drcLevel_;
            }

            // With the DRC manager, after the quest items' (0x102111E0): the macro map's state from
            // +0xCC8 (0x102AAE70 -> 0x101BE220 -> 0x10214A30)
            if (DRCManager* drc = DRCManager::instance())
                if (APPMacroMap* map = drc->macroMap()) map->stateRestore(macromap_);
        }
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

bool SaveManager::missionItemsLose(core::Vec3 position, bool keep) {
    // 0x101BD2C0
    const Universe* u = Universe::instance();
    const i32 map = u ? const_cast<Universe*>(u)->gameFlow().mapId() : 0;
    if (!map || quest_.missionItems.empty() || quest_.missionItems.front().type == -1) return false;
    if (keep) {
        QuestItemLost r;
        r.id = quest_.lostItems.empty() ? 0 : quest_.lostItems.back().id + 1;
        r.world = map;
        r.position = position;
        r.items = quest_.missionItems;  // 0x10199CB0
        char text[96];
        std::snprintf(text, sizeof text, "save: %zu mission items lost, record %u at %.3f %.3f %.3f in map %d",
                      r.items.size(), r.id, r.position.x, r.position.y, r.position.z, map);
        note(text);
        quest_.lostItems.push_back(std::move(r));
    } else {
        note("save: mission items lost");
    }

    quest_.missionItems.clear();
    return true;
}

std::vector<SaveManager::QuestItemLost> SaveManager::lostItemsOfMap(i32 map) const {
    // 0x101BB610: the out list emptied first; every record of the map, in order
    std::vector<QuestItemLost> out;
    if (!map) return out;
    for (const QuestItemLost& r : quest_.lostItems)
        if (r.world == map) out.push_back(r);

    return out;
}

bool SaveManager::lostItemsFound(u32 id) {
    // 0x101BCB10
    for (auto it = quest_.lostItems.begin(); it != quest_.lostItems.end(); ++it) {
        if (it->id != id) continue;
        char text[96];
        std::snprintf(text, sizeof text, "save: lost record %u found, %zu mission items back", id, it->items.size());
        note(text);
        quest_.missionItems.insert(quest_.missionItems.end(), it->items.begin(), it->items.end());
        quest_.lostItems.erase(it);

        return true;
    }

    return false;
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

void SaveManager::lastZombieRecord(i32 map, core::Vec3 position, bool infected) {
    // 0x101BFE90: the dead survivor's DNA, position and carried items are copied before the
    // snapshot and before 0x101BB790 replaces the player state. The live backpack is authoritative.
    if (!hasProfile_ || !map) return;
    LastZombie record;
    record.map = map;
    record.position = position;
    record.infected = infected;  // +0xCB8
    const PlayerManager* pm = PlayerManager::instance();
    if (const Player* player = pm ? pm->player(0) : nullptr) record.backpackLevel = player->drcLevel;
    const reflx::View state = viewOf(profile_).structField("player").structField("state");
    record.score = state.structField("score").u32Field("currentScore").value_or(0);
    if (const Node* dna = state.structField("character").rawNode()) record.dna = *dna;
    const DRCManager* drc = DRCManager::instance();
    if (const AppInventory* inv = drc ? drc->inventory() : nullptr) {
        // 0x101BFE90 calls 0x101F9BF0(record.inventory, 1): its true flag
        // skips the initial Browning, bat and both torch states. The save's
        // ordinary inventory snapshot calls the same function without this filter.
        auto retained = [](i32 type) { return type != 1 && type != 6 && type != 0x1F6 && type != 0x1F7; };
        for (i32 i = 0; i < inv->slotCount(); i++) {
            const auto& item = inv->slot(i);
            if (item.type >= 0 && item.count != 0 && retained(item.type))
                record.inventory.push_back({item.type, item.count});
        }

        for (i32 i = 0; i < inv->holsterCount(); i++) {
            const auto& item = inv->holster(i);
            if (item.type >= 0 && item.count != 0 && retained(item.type))
                record.inventory.push_back({item.type, item.count});
        }
    }

    lastZombie_ = std::move(record);
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& zombie = objectField(player, "lastZombie", "rabbids_save::PlayerZombie");
    setBool(zombie, "fakePlayerZombie", false);
    setBool(zombie, "m_IsInfected", infected);
    setI32(zombie, "backpackLevel", lastZombie_.backpackLevel);
    setU32(zombie, "ScoreWhenDead", lastZombie_.score);
    setVec3(zombie, "position", position);
    setI32(objectField(zombie, "world", "data::EnumRef"), "m_value", map);
    if (lastZombie_.dna.hash) {
        Node& character = field(zombie, "CharacterDNA", 0x20);
        character.children = {lastZombie_.dna};
    }

    Node& content = objectField(zombie, "inventory", "rabbids_save::InventoryContent");
    Node& items = array(content, "items");
    for (const ZombieItem& item : lastZombie_.inventory) {
        Node n = makeNode("rabbids_save::Item", 0x20, 4);
        setI32(n, "type", item.type);
        setU32(n, "count", u32(item.count));
        items.children.push_back(std::move(n));
    }

    setI32(objectField(player, "zombifiedMapId", "data::EnumRef"), "m_value", map);
    note(infected ? "death: the previous survivor's zombie recorded (infected)"
                  : "death: the previous survivor's zombie recorded (not infected: a body)");
}

void SaveManager::lastZombieClear() {
    // 0x101BDE40: +0xC18 map, +0xC20..28 position, +0xC2C inventory,
    // +0xCB0 score, +0xCBC zombified map and +0xCC4 state (DAT_1037C864 = 0).
    // DNA, backpack level, infection and fake flags are retained.
    lastZombie_.map = 0;
    lastZombie_.position = {};
    lastZombie_.inventory.clear();
    lastZombie_.score = 0;
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& zombie = objectField(player, "lastZombie", "rabbids_save::PlayerZombie");
    setI32(objectField(zombie, "world", "data::EnumRef"), "m_value", 0);
    setVec3(zombie, "position", {});
    array(objectField(zombie, "inventory", "rabbids_save::InventoryContent"), "items");
    setU32(zombie, "ScoreWhenDead", 0);
    setI32(objectField(player, "zombifiedMapId", "data::EnumRef"), "m_value", 0);
    setKey(player, "zombifiedWog", 0);
}

void SaveManager::lastZombieFamilySet(i32 family, u32 enumKey) {
    // 0x101BE8A0 -> 0x102FE270: copy both words of the record's
    // m_SpawnData.m_Family (+0xC58), leaving every other DNA choice intact.
    Node& spawn = objectField(lastZombie_.dna, "m_SpawnData", "rabbids::Entity_ChoosenSpawnData_Extended");
    Node& ref = objectField(spawn, "m_Family", "data::EnumRef");
    setI32(ref, "m_value", family);
    put32(field(ref, "m_enumKey", 0x27), enumKey);
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& record = objectField(player, "lastZombie", "rabbids_save::PlayerZombie");
    field(record, "CharacterDNA", 0x20).children = {lastZombie_.dna};
}

const SaveManager::LastZombie* SaveManager::lastZombieForMap(i32 map) const {
    // 0x101BCD00: a record is offered only in the map where the survivor died.
    return map && lastZombie_.map == map ? &lastZombie_ : nullptr;
}

void SaveManager::rebirth(bool useRebirthState) {
    // 0x101BB790: one replacement per survivor. Preserve the dead survivor's score and time,
    // then replace only the player state; missions, worlds and the zombie record survive.
    if (!hasProfile_ || newCharacter_) return;
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& old = objectField(player, "state", "rabbids_save::PlayerState");
    const reflx::View before = viewOf(old);

    lastDeathScore_ = before.structField("score").u32Field("currentScore").value_or(0);
    const f32 playTime = before.f32Field("playTime").value_or(0);
    const i32 current = before.structField("character").u32Field("name").value_or(0);
    Node& stats = objectField(player, "stats", "rabbids_save::PlayerStats");
    const reflx::View previous = viewOf(stats);

    setU32(stats, "deaths", previous.u32Field("deaths").value_or(0) + 1);
    setU32(stats, "highScore", std::max(previous.u32Field("highScore").value_or(0), lastDeathScore_));
    setF32(stats, "combinedPlayTime", previous.f32Field("combinedPlayTime").value_or(0) + playTime);
    const Node* replacement =
        useRebirthState ? &rebirthState_ : viewOf(defaultProfile_).structField("player").structField("state").rawNode();
    if (!replacement || !replacement->hash) return;
    field(player, "state", 0x20).children = {*replacement};
    Node& state = objectField(player, "state", "rabbids_save::PlayerState");
    rebirthTorchesFill(state);  // 0x101BDDF0
    setBool(state, "newCharacter", true);
    if (PlayerManager* pm = PlayerManager::instance()) {
        const PlayerManager::Survivor selected = pm->survivorNext(current, usedCharacters_);
        Node& dna = objectField(state, "character", "rabbids_save::PlayerDna");
        setU32(dna, "name", selected.index);
        Node& spawn = objectField(dna, "m_SpawnData", "rabbids::Entity_ChoosenSpawnData_Extended");
        static constexpr const char* fields[] = {"m_Family",     "m_Template",     "m_ShapeIdx",      "m_HeadId",
                                                 "m_SkinSet",    "m_SkinColor",    "m_UpBodyMat",     "m_UpBodyColor",
                                                 "m_LowBodyMat", "m_LowBodyColor", "m_BankSoundIndex"};

        for (size_t i = 0; i < std::size(fields); i++) {
            if (i == 2 || i == 10)
                setI32(spawn, fields[i], selected.spawn[i]);
            else
                setI32(objectField(spawn, fields[i], "data::EnumRef"), "m_value", selected.spawn[i]);
        }

        setBool(objectField(dna, "idInfos", "rabbids::CharacterIdInfos"), "m_IsWoman", selected.woman);
        charactersSet(profile_, usedCharacters_);
    }

    treeRead();
    note("rebirth: player state replaced from the universe's template");
}

reflx::View SaveManager::spawnData() const {
    if (!hasProfile_) return {};
    return viewOf(profile_)
        .structField("player")
        .structField("state")
        .structField("character")
        .structField("m_SpawnData");
}

reflx::View SaveManager::characterDna() const {
    if (!hasProfile_) return {};
    return viewOf(profile_).structField("player").structField("state").structField("character");
}

u32 SaveManager::deathBestScore() const {
    // 0x1019EB40 / 0x1019E870: the campaign's profile high score or the
    // global Survival score, before the recap's max with this life.
    return survivorMode_
               ? viewOf(global_).u32Field("survivorHighScore").value_or(0)
               : viewOf(profile_).structField("player").structField("stats").u32Field("highScore").value_or(0);
}

u32 SaveManager::profileHighScore() const {
    if (!hasProfile_) return 0;
    return viewOf(profile_).structField("player").structField("stats").u32Field("highScore").value_or(0);
}

u32 SaveManager::survivorIndex() const {
    // The active PlayerDna's name, read by 0x102D8FB0 when the next name is selected.
    if (!hasProfile_) return 0;
    return viewOf(profile_)
        .structField("player")
        .structField("state")
        .structField("character")
        .u32Field("name")
        .value_or(0);
}

void SaveManager::newCharacterClear() {
    // 0x101BFCC0: +0xB00 = 0 (its DNA's name, id infos and spawn data are the rebirth's here, T88)
    if (!hasProfile_) return;
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& state = objectField(player, "state", "rabbids_save::PlayerState");
    setBool(state, "newCharacter", false);
    newCharacter_ = false;
    note("rebirth: the new character's flag cleared at the player manager's start");
}

void SaveManager::newCharacterIdentitySet(i32 firstName, i32 lastName, i32 job, i32 age, bool woman) {
    // 0x101BFCC0
    if (!hasProfile_ || !newCharacter_) return;
    Node& state =
        objectField(objectField(profile_, "player", "rabbids_save::Player"), "state", "rabbids_save::PlayerState");
    Node& dna = objectField(state, "character", "rabbids_save::PlayerDna");

    // 0x101BFCC0 clears the UTF-16 string. 0x707FE0 writes the terminator too:
    // even an empty string has a unit count of one and a UTF-16 NUL.
    Node& profileName = field(dna, "profileName", 0x34);
    put32(profileName, 1);
    profileName.value.resize(6, 0);
    Node& ids = objectField(dna, "idInfos", "rabbids::CharacterIdInfos");
    setU32(ids, "m_FirstName", u32(firstName));
    setU32(ids, "m_LastName", u32(lastName));
    setU32(ids, "m_Job", u32(job));
    setI32(ids, "m_Age", age);
    setBool(ids, "m_IsWoman", woman);
}

void SaveManager::newCharacterLookSet(const Shape_Manager::SpawnData& look) {
    // 0x102D9470 -> 0x1027B930 -> 0x101BFCC0 copies the preview's resolved
    // Entity_ChoosenSpawnData back into the current DNA, including its chosen
    // skin and outfit materials. Copying only the accessory left later
    // survivors' first-person arms with the pre-preview skin colour.
    if (!hasProfile_ || !newCharacter_) return;
    Node& state =
        objectField(objectField(profile_, "player", "rabbids_save::Player"), "state", "rabbids_save::PlayerState");
    Node& dna = objectField(state, "character", "rabbids_save::PlayerDna");
    Node& spawn = objectField(dna, "m_SpawnData", "rabbids::Entity_ChoosenSpawnData_Extended");

    setI32(spawn, "m_ShapeIdx", look.shape);
    for (const auto& [name, value] :
         std::initializer_list<std::pair<const char*, i32>>{{"m_HeadId", look.head},
                                                            {"m_SkinSet", look.skinSet},
                                                            {"m_SkinColor", look.skinColor},
                                                            {"m_UpBodyMat", look.upBodyMat},
                                                            {"m_UpBodyColor", look.upBodyColor},
                                                            {"m_LowBodyMat", look.lowBodyMat},
                                                            {"m_LowBodyColor", look.lowBodyColor}})
        setI32(objectField(spawn, name, "data::EnumRef"), "m_value", value);
    setI32(spawn, "m_AccessoryIdx", look.accessory);
    setBool(spawn, "m_bHasHat", look.hasHat);
}

void SaveManager::gameOver() {
    // 0x101BFB60(1): mark the profile finished (+0xAFC), count the death (+0xBC4) and zero the
    // state's health (+0xB84: PlayerState.health, between loadedWog and kills). The slot's `dead`
    // (0x101BF100: that health is 0) and the score it keeps (+0xBC0) come from here: a Survival
    // game over reads as a dead survivor with his score, not as a completed game.
    if (!hasProfile_) return;
    Node& player = objectField(profile_, "player", "rabbids_save::Player");
    Node& state = objectField(player, "state", "rabbids_save::PlayerState");
    lastDeathScore_ = viewOf(state).structField("score").u32Field("currentScore").value_or(0);
    Node& stats = objectField(player, "stats", "rabbids_save::PlayerStats");
    setU32(stats, "deaths", viewOf(stats).u32Field("deaths").value_or(0) + 1);
    setBool(profile_, "gameover", true);
    health_ = 0.0f;  // +0xB84, which treeUpdate writes into the state
    hasHealth_ = true;
    setF32(state, "health", 0.0f);
    note("death: profile marked game over");
}

void SaveManager::gameOverMark() {
    // 0x101BFB60(0), from Exec_SaveAndGoToMainMenu (0x10022080): only the profile's gameover flag
    // (+0xAFC). The death count and the score are the argument-1 form's (gameOver()).
    if (!hasProfile_) return;
    setBool(profile_, "gameover", true);
    note("ending: profile marked game over");
}

void SaveManager::deathRecap() {
    // 0x101A3D30, sent after the death screen's three seconds.
    // keep the exact survivor and best-score numbers for the flow log and Survival high score.
    const reflx::View stats = viewOf(profile_).structField("player").structField("stats");
    u32 best = stats.u32Field("highScore").value_or(0);
    if (survivorMode_) {
        best = viewOf(global_).u32Field("survivorHighScore").value_or(0);
        if (lastDeathScore_ > best) {
            best = lastDeathScore_;
            setU32(global_, "survivorHighScore", best);
            changed();  // 0x101BCDE0
        }
    }

    FlowEvent event{FlowEvent::kNote};
    std::snprintf(event.text, sizeof(event.text), "death: recap score %u best %u deaths %u", lastDeathScore_, best,
                  stats.u32Field("deaths").value_or(0));
    flowLogAdd(event);
}

i32 SaveManager::currentMap() const {
    const Universe* u = Universe::instance();
    const i32 active = u ? const_cast<Universe*>(u)->gameFlow().mapId() : 0;

    // The menu loads the slot before the state/world initialises and MapOverwriter publishes its
    // map id. A saved object's init already needs the resume map's records at that point.
    return active ? active : resumeMapId_;
}

}  // namespace rabbids
