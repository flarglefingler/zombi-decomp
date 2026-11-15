#include "rabbids/flow/map_overwriter.h"
#include "rabbids/managers/achievement_manager/achievement_manager.h"

#include <cstdio>

#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/ai_director.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/managers/level_manager.h"
#include "rabbids/managers/weather_manager.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {
// DAT_1035EC94: the map type of the session (MapOverwriter's m_MapType at its init)
i32 g_mapType = 0;

}  // namespace

MapOverwriter::MapOverwriter(const reflx::View& values) {
    // 0x10242D70; the values (registration 0x10244230)
    priority_ = values.i32Field("m_priority").value_or(0);
    mapId_ = zd_EnumValue(values, "m_MapId");
    rebirthRule_ = values.i32Field("m_RebirthRule").value_or(0);
    rebirthMapId_ = zd_EnumValue(values, "m_RebirthMapId");
    rebirthWogByMission_ = KeyByMission(values.structField("m_RebirthWogByMission"));
    mapType_ = values.i32Field("m_MapType").value_or(0);
    weatherState_ = values.i32Field("m_WeatherManager_State").value_or(0);
    levelManager_ = LevelManager_Struct(values.structField("m_LevelManager_Struct"));
    achievements_ = values.structField("m_AchievementManager_Struct");
    activateRTS_ = values.boolField("m_activateRTS").value_or(false);
    gameModeType_ = values.i32Field("m_GameModeType").value_or(0);
    lifePool_ = values.i32Field("m_LifePool").value_or(-2);
    displayDPadInterface_ = values.boolField("m_displayDPadInterface").value_or(false);
    cheatBuddha_ = values.boolField("m_Cheat_Buddha").value_or(false);
    aiDirectorIsUsed_ = values.boolField("m_AIDirector_IsUsed").value_or(true);
    missionForced2_ = values.i32Field("m_Mission_Forced2").value_or(-1);
}

bool MapOverwriter::priorityTake() {
    zd_GameFlow* flow = zd_GameFlow::instance();
    applies_ = flow && (flow->flags() & zd_GameFlow::kFlagSessionSetUp);
    if (applies_) applies_ = priority_ >= flow->priority();
    if (applies_) flow->prioritySet(priority_);

    return applies_;
}

void MapOverwriter::zd_Reset() {
    // 0x10244090
    applies_ = true;
    priorityTake();
}

void MapOverwriter::zd_Init() {
    // 0x10243D30
    if (!applies_ || !priorityTake()) return;
    zd_GameFlow* flow = zd_GameFlow::instance();
    if (!activateRTS_) {
        // 0x10243D9F: the AI director's dataset id (m_Mission_Forced2) and priority (+0x418, +0x420: 0x1029F730), which
        // the sections' starts choose their paths by. [I] The original reads the director without a null check
        if (AIManager* manager = AIManager::instance(); manager && manager->director())
            manager->director()->datasetSet(missionForced2_, priority_);
        if (mapId_ != 0) flow->mapIdSet(mapId_);  // GF+0xA8 (0x102FE270), the async downloads' 0x102EDAB0 [I]

        // 0x10243DE4: only a non-null map and nonempty state table replace the existing override.
        if (rebirthMapId_ && !rebirthWogByMission_.keys.empty())
            flow->rebirthOverrideSet(rebirthMapId_, rebirthWogByMission_);  // 0x101A0BD0
        flow->rebirthRuleSet(rebirthRule_);  // 0x102439D0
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
    if (cheatBuddha_)
        if (Universe* universe = Universe::instance()) universe->cheats().buddha = true;

    // 0x10243ED6: without m_AIDirector_IsUsed the director's flags (+0x428) cleared of bit 0 and bit 1 set (0x1029F290)
    if (!aiDirectorIsUsed_)
        if (AIManager* manager = AIManager::instance(); manager && manager->director())
            manager->director()->usedSet(false);

    // (slib::ai's sound propagation and GMat debug)
    // 0x10243F1A: the game manager's +0x30 (m_LifePool unless -2) and +0x34 (m_MapType)
    if (GameManager* game = GameManager::instance()) {
        if (lifePool_ != -2) game->lifePoolSet(lifePool_);
        game->mapTypeSet(mapType_);
    }

    // The weather state is the MapOverwriter's three-way call at 0x10243D30.
    if (WeatherManager* weather = WeatherManager::instance()) weather->stateSet(weatherState_);
    g_mapType = mapType_;  // DAT_1035EC94
    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "MapOverwriter: map %d (priority %d), map id %d", mapId_, priority_,
                  flow->mapId());
    zd_FlowLogAdd(e);
}

void MapOverwriter::zd_Start() {
    // 0x10243BC0
    if (!applies_ || !priorityTake()) return;
    zd_GameFlow* flow = zd_GameFlow::instance();

    // 0x102428B0, then AIManager +0x6C vt+0x48. Independent of the enemy-manager flag.
    if (AchievementManager* manager = AchievementManager::instance()) {
        manager->structSet(achievements_);
        manager->worldInit();
    }

    // (the enemy manager's struct with m_EnemyManager_IsUsed, 0x102429E0 / 0x10243660)
    if (flow->mapType() == 4) flow->mapTypeSet(gameModeType_);  // GF+0x88
    const bool multiplayer = (flow->flags() & zd_GameFlow::kFlagMultiplayer) != 0;
    if (multiplayer != activateRTS_) {
        // GF+0x84 ^= 0x40, then WOR_Reinit. [I] No campaign world sets m_activateRTS
        flow->flagsToggle(zd_GameFlow::kFlagMultiplayer);
        g_AIFunctionTable->WOR_Reinit();
    }
}

MapOverwriter_PlayerStart::MapOverwriter_PlayerStart(const reflx::View& values) {
    // 0x10242FC0
    playerStart_ = values.keyField("m_PlayerStart").value_or(0);
}

void MapOverwriter_PlayerStart::zd_Init() {
    // 0x10243FB0
    const zd_GameFlow* flow = zd_GameFlow::instance();
    if (!flow || !(flow->flags() & zd_GameFlow::kFlagSessionSetUp)) return;
    LevelManager* lm = LevelManager::instance();
    if (!lm) return;
    lm->spawnSet(0, playerStart_ ? g_ai_EngineInterface->zd_LevelObjectGet(playerStart_) : nullptr);
    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "MapOverwriter_PlayerStart: the player spawn %08X", playerStart_);
    zd_FlowLogAdd(e);
}

}  // namespace rabbids
