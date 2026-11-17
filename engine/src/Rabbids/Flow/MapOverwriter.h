#pragma once

#include "Abi/AiModel.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Reflection/Reflection.h"

// A world's own AI modifiers that set the session up for its map (docs/gameplay/flow/streaming.md 5):
// they act when the game flow's session set-up (state 0xC: GF+0x84 bit 2) is on, which the world's
// reinit at the end of loading (WOR_Reinit, 0x1019DA00) brings: their reset (vt+0x10) and init
// (vt+0x14) run again then.
namespace Rabbids {

// rabbids::MapOverwriter (hash 0xEA440FDF, 0x4F8 bytes; registration 0x10244230, constructor
// 0x10242D70, vtable 0x10343F38): the map's id, type and priority, the level manager's spawns, the
// rebirth's overrides, the managers' set-ups. Of the loaded ones, those of the highest priority
// (GF+0xD4, the session's) apply.
class MapOverwriter final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MapOverwriter";

    explicit MapOverwriter(const reflx::View& values);

    // vt+0x10 (0x10244090): +0x4F0 = the session's set-up is on and m_priority is at least the
    // session's priority, which it raises to m_priority
    void reset() override;

    // vt+0x14 (0x10243D30): when +0x4F0 still holds (the priority checked again), the map's set-up:
    // GF+0xA8 the map id and the rebirth rule (0x102439D0), or with m_activateRTS the level manager's
    // spawns (0x10286B50); then the player manager's m_ForceUseNetworkPlayer (+0x44 = 1) and its HUD
    // flags (the d-pad's bit 2, and 4), DAT_1035EC94 the map type.
    // Also: the AI director's dataset id and priority (0x1029F730(m_Mission_Forced2, m_priority): the
    // sections' paths are chosen by it, rabbids::Section_LD) and, without m_AIDirector_IsUsed, its flags
    // (0x1029F290), then the game manager's +0x30 / +0x34 (m_LifePool unless -2, m_MapType: Section_LD's random
    // lists pick their pair of limits by it).
    // [I] Not mirrored: the async download manager's (0x102EDAB0), the RTS branch (m_activateRTS), the
    // sound propagation and the GMat debug (slib::ai vt+0x12C, +0x4C)
    void init() override;

    // vt+0x18 (0x10243BC0): the first apply's: when +0x4F0 (the priority checked again), the enemy
    // manager's struct (m_EnemyManager_IsUsed), the achievements, GF+0x88 = m_GameModeType when it
    // was 4, the multiplayer bit (GF+0x84 & 0x40) brought to m_activateRTS with WOR_Reinit. [I] Of
    // those only the flow's two are mirrored
    void start() override;

    i32 mapId() const { return m_MapId; }

private:
    // m_LifePool's value that leaves the game manager's life pool unchanged
    static constexpr i32 kLifePoolUnchanged = -2;

    // 0x10244090's and 0x10243D30's priority test (+0x4F0): the set-up on, m_priority >= GF+0xD4
    // (then raised to it)
    bool priorityTake();

    i32 m_priority = 0;          // +0x30 m_priority
    i32 m_MapId = 0;             // +0x34 m_MapId
    i32 m_RebirthRule = 0;       // +0x3C m_RebirthRule
    i32 m_RebirthMapId = 0;      // +0x40 m_RebirthMapId
    KeyByMission rebirthWogByMission_;  // +0x48
    i32 m_MapType = 0;           // +0x58 m_MapType
    i32 m_WeatherManager_State = 0;      // m_WeatherManager_State
    reflx::View m_AchievementManager_Struct;             // +0x144 m_AchievementManager_Struct
    LevelManager_Struct levelManager_;  // +0x94
    bool m_AIDirector_IsUsed = true;  // +0x140 m_AIDirector_IsUsed
    bool activateRTS_ = false;  // +0x154
    i32 gameModeType_ = 0;      // +0x158
    i32 m_LifePool = kLifePoolUnchanged;  // +0x15C m_LifePool (-2: unchanged)
    bool displayDPadInterface_ = false;  // +0x160
    bool m_Cheat_Buddha = false;           // +0x161 m_Cheat_Buddha
    i32 m_Mission_Forced2 = -1;  // +0x164 m_Mission_Forced2 (an int, -1 by default: the AI director's dataset id)
    bool applies_ = false;      // +0x4F0
};

// rabbids::MapOverwriter_PlayerStart (hash 0x4C1F57A7, 0x2C bytes; registration 0x102448E0,
// constructor 0x10242FC0, vtable 0x10343FB8): the player spawn of the airlocks', rooms' and shelters'
// _LD worlds (m_PlayerStart +0x24).
class MapOverwriter_PlayerStart final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::MapOverwriter_PlayerStart";

    explicit MapOverwriter_PlayerStart(const reflx::View& values);

    // vt+0x14 (0x10243FB0): with the session's set-up on (GF+0x84 bit 2) and the level manager, its
    // player spawn (0x10286AB0(0, m_PlayerStart))
    void init() override;

private:
    u32 playerStart_ = 0;  // +0x24
};

}  // namespace Rabbids
