#include "Rabbids/Managers/level_manager.h"

#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

namespace {

std::vector<u32> keys(const reflx::View& v, const char* name) {
    std::vector<u32> out;
    for (size_t i = 0, n = v.arraySize(name); i < n; i++) out.push_back(v.keyElement(name, i).value_or(0));
    return out;
}

// A list's pick: one draw of the generator (DAT_1035C010), its value modulo the count; the
// element's object (an empty slot's none)
OBJ* pick(const std::vector<u32>& list) {
    if (list.empty()) return nullptr;
    const i32 n = i32(list.size());
    const u32 key = list[size_t(i32(g_zd_Random.step()) % n)];
    return key ? g_ai_EngineInterface->levelObjectGet(key) : nullptr;
}

}  // namespace

LevelManager_Struct::LevelManager_Struct(const reflx::View& v) {
    spawnsPlayer = keys(v, "m_Spawns_Player");
    spawnsCommander = keys(v, "m_Spawns_Commander");
    spawnsPlayerDeathmatch = keys(v, "m_Spawns_Player_Deathmatch");
    spawnsCommanderDeathmatch = keys(v, "m_Spawns_Commander_Deathmatch");
}

LevelManager::LevelManager(const reflx::View&) {}

LevelManager::~LevelManager() {
    if (AIManager* m = AIManager::instance(); m && m->level() == this) m->levelSet(nullptr);
}

void LevelManager::init() {
    // vt+0x0C (0x10286CA0)
    if (AIManager* m = AIManager::instance()) m->levelSet(this);
}

LevelManager* LevelManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->level() : nullptr;
}

void LevelManager::spawnSet(i32 type, OBJ* spawn) {
    // 0x10286AB0
    if (type == 1)
        spawnCommander_ = spawn;
    else
        spawnPlayer_ = spawn;
}

void LevelManager::structSet(const LevelManager_Struct& s) {
    // 0x10286B50: the lists copied (0x101E7DF0), the player's spawn (0x102869D0), the commander's
    // (0x102868F0), the copies freed (0x102431F0)
    struct_ = s;
    const GameFlow* flow = GameFlow::instance();
    const bool multiplayer = flow && (flow->flags() & GameFlow::kFlagMultiplayer);
    const i32 mapType = flow ? flow->mapType() : 4;

    // 0x102869D0: single player from m_Spawns_Player; in multiplayer by the map type (0, 3 the
    // deathmatch list; 1, 2 m_Spawns_Player; [I] another type: none)
    if (!multiplayer)
        spawnPlayer_ = pick(struct_.spawnsPlayer);
    else if (mapType == 0 || mapType == 3)
        spawnPlayer_ = pick(struct_.spawnsPlayerDeathmatch);
    else if (mapType == 1 || mapType == 2)
        spawnPlayer_ = pick(struct_.spawnsPlayer);
    else
        spawnPlayer_ = nullptr;

    // 0x102868F0: in multiplayer with map type 0 or 3 the deathmatch commanders' list first (taken
    // when its pick has an object); else, or without one, m_Spawns_Commander
    if (multiplayer && (mapType == 0 || mapType == 3) && !struct_.spawnsCommanderDeathmatch.empty())
        if (OBJ* o = pick(struct_.spawnsCommanderDeathmatch)) {
            spawnCommander_ = o;
            return;
        }
    spawnCommander_ = pick(struct_.spawnsCommander);
}

}  // namespace rabbids
