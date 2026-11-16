#include "Rabbids/Flow/map_overwriter.h"
#include "Rabbids/Managers/achievement_manager.h"

#include <cstdio>

#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/ai_director.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Managers/level_manager.h"
#include "Rabbids/Managers/weather_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {
// DAT_1035EC94: the map type of the session (MapOverwriter's m_MapType at its init)
i32 g_mapType = 0;

}  // namespace

MapOverwriter::MapOverwriter(const reflx::View& values) {
    // 0x10242D70; the values (registration 0x10244230)
    m_priority = values.i32Field("m_priority").value_or(0);
    m_MapId = enumValue(values, "m_MapId");
    m_RebirthRule = values.i32Field("m_RebirthRule").value_or(0);
    m_RebirthMapId = enumValue(values, "m_RebirthMapId");
    rebirthWogByMission_ = KeyByMission(values.structField("m_RebirthWogByMission"));
    m_MapType = values.i32Field("m_MapType").value_or(0);
    m_WeatherManager_State = values.i32Field("m_WeatherManager_State").value_or(0);
    levelManager_ = LevelManager_Struct(values.structField("m_LevelManager_Struct"));
    m_AchievementManager_Struct = values.structField("m_AchievementManager_Struct");
    activateRTS_ = values.boolField("m_activateRTS").value_or(false);
    gameModeType_ = values.i32Field("m_GameModeType").value_or(0);
    m_LifePool = values.i32Field("m_LifePool").value_or(-2);
    displayDPadInterface_ = values.boolField("m_displayDPadInterface").value_or(false);
    m_Cheat_Buddha = values.boolField("m_Cheat_Buddha").value_or(false);
    m_AIDirector_IsUsed = values.boolField("m_AIDirector_IsUsed").value_or(true);
    m_Mission_Forced2 = values.i32Field("m_Mission_Forced2").value_or(-1);
}

bool MapOverwriter::priorityTake() {
    GameFlow* flow = GameFlow::instance();
    applies_ = flow && (flow->flags() & GameFlow::kFlagSessionSetUp);
    if (applies_) applies_ = m_priority >= flow->priority();
    if (applies_) flow->prioritySet(m_priority);

    return applies_;
}

void MapOverwriter::reset() {
    // 0x10244090
    applies_ = true;
    priorityTake();
}

void MapOverwriter::init() {
    // 0x10243D30
    if (!applies_ || !priorityTake()) return;
    GameFlow* flow = GameFlow::instance();
    if (!activateRTS_) {
        // 0x10243D9F: the AI director's dataset id (m_Mission_Forced2) and priority (+0x418, +0x420: 0x1029F730), which
        // the sections' starts choose their paths by. [I] The original reads the director without a null check
        if (AIManager* manager = AIManager::instance(); manager && manager->director())
            manager->director()->datasetSet(m_Mission_Forced2, m_priority);
        if (m_MapId != 0) flow->mapIdSet(m_MapId);  // GF+0xA8 (0x102FE270), the async downloads' 0x102EDAB0 [I]

        // 0x10243DE4: only a non-null map and nonempty state table replace the existing override.
        if (m_RebirthMapId && !rebirthWogByMission_.keys.empty())
            flow->rebirthOverrideSet(m_RebirthMapId, rebirthWogByMission_);  // 0x101A0BD0
        flow->rebirthRuleSet(m_RebirthRule);  // 0x102439D0
    } else {
        // The RTS branch (the asymmetric multiplayer's worlds): the viewport manager's limits
        // (0x102D32F0, 0x102D32B0, 0x102D32E0, 0x102D3320, 0x102D3300: [I] not mirrored), then the level
        // manager's spawns from m_LevelManager_Struct (0x10286B50). Only this branch sets them: a
        // campaign world's spawn is its MapOverwriter_PlayerStart's
        if (LevelManager* lm = LevelManager::instance()) lm->structSet(levelManager_);
    }

    if (PlayerManager* pm = PlayerManager::instance()) {
        pm->forceUseNetworkPlayerSet(true);  // +0x44 = 1
        pm->hudFlagsSet((pm->hudFlags() & ~2u) | (displayDPadInterface_ ? 2u : 0u) | 4u);  // +0x11E8
    }

    // 0x10243F4A: m_Cheat_Buddha (+0x161) sets the Universe's Buddha cheat (+0x106C); no shipped
    // MapOverwriter has it (the 74 of the data and the class default are 0)
    if (m_Cheat_Buddha)
        if (Universe* universe = Universe::instance()) universe->cheats().buddha = true;

    // 0x10243ED6: without m_AIDirector_IsUsed the director's flags (+0x428) cleared of bit 0 and bit 1 set (0x1029F290)
    if (!m_AIDirector_IsUsed)
        if (AIManager* manager = AIManager::instance(); manager && manager->director())
            manager->director()->usedSet(false);

    // (slib::ai's sound propagation and GMat debug)
    // 0x10243F1A: the game manager's +0x30 (m_LifePool unless -2) and +0x34 (m_MapType)
    if (GameManager* game = GameManager::instance()) {
        if (m_LifePool != -2) game->lifePoolSet(m_LifePool);
        game->mapTypeSet(m_MapType);
    }

    // The weather state is the MapOverwriter's three-way call at 0x10243D30.
    if (WeatherManager* weather = WeatherManager::instance()) weather->stateSet(m_WeatherManager_State);
    g_mapType = m_MapType;  // DAT_1035EC94
    FlowEvent e{FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "MapOverwriter: map %d (priority %d), map id %d", m_MapId, m_priority,
                  flow->mapId());
    flowLogAdd(e);
}

void MapOverwriter::start() {
    // 0x10243BC0
    if (!applies_ || !priorityTake()) return;
    GameFlow* flow = GameFlow::instance();

    // 0x102428B0, then AIManager +0x6C vt+0x48. Independent of the enemy-manager flag.
    if (AchievementManager* manager = AchievementManager::instance()) {
        manager->structSet(m_AchievementManager_Struct);
        manager->worldInit();
    }

    // (the enemy manager's struct with m_EnemyManager_IsUsed, 0x102429E0 / 0x10243660)
    if (flow->mapType() == 4) flow->mapTypeSet(gameModeType_);  // GF+0x88
    const bool multiplayer = (flow->flags() & GameFlow::kFlagMultiplayer) != 0;
    if (multiplayer != activateRTS_) {
        // GF+0x84 ^= 0x40, then WOR_Reinit. [I] No campaign world sets m_activateRTS
        flow->flagsToggle(GameFlow::kFlagMultiplayer);
        g_AIFunctionTable->WOR_Reinit();
    }
}

MapOverwriter_PlayerStart::MapOverwriter_PlayerStart(const reflx::View& values) {
    // 0x10242FC0
    playerStart_ = values.keyField("m_PlayerStart").value_or(0);
}

void MapOverwriter_PlayerStart::init() {
    // 0x10243FB0
    const GameFlow* flow = GameFlow::instance();
    if (!flow || !(flow->flags() & GameFlow::kFlagSessionSetUp)) return;
    LevelManager* lm = LevelManager::instance();
    if (!lm) return;
    lm->spawnSet(0, playerStart_ ? g_ai_EngineInterface->levelObjectGet(playerStart_) : nullptr);
    FlowEvent e{FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "MapOverwriter_PlayerStart: the player spawn %08X", playerStart_);
    flowLogAdd(e);
}

}  // namespace rabbids
