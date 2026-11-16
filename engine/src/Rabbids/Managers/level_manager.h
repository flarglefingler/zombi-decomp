#pragma once

#include <vector>

#include "Abi/ai_model.h"
#include "Abi/handles.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::LevelManager (Mng_Level.obj in _kit_interne; hash 0xA8FB9C40, 0xA8 bytes; registration
// 0x10286D50, constructor 0x10286660): the level's player spawns, which the rabbids::MapOverwriter of
// the session's map sets (its m_LevelManager_Struct, 0x10286B50) and a rabbids::MapOverwriter_PlayerStart
// overrides (0x10286AB0); the game flow's start (state 0x13) places the players there
// (docs/gameplay/flow/streaming.md 5). The checkpoints (rabbids::CheckPoint, 0x10286F70) are the objects that set its player spawn (Gameplay/Props/check_point.h).
namespace rabbids {

// rabbids::LevelManager_Struct: the spawns' lists (+0 m_Spawns_Player, +0x10 m_Spawns_Commander,
// +0x20 / +0x30 the deathmatch ones), object keys (0 for an empty slot)
struct LevelManager_Struct {
    std::vector<u32> spawnsPlayer, spawnsCommander, spawnsPlayerDeathmatch, spawnsCommanderDeathmatch;
    LevelManager_Struct() = default;
    explicit LevelManager_Struct(const reflx::View& v);
};

class LevelManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::LevelManager";

    explicit LevelManager(const reflx::View& values);
    ~LevelManager() override;

    // vt+0x0C (0x10286CA0): the AI manager's +0x3C
    void init() override;

    // The AI manager's +0x3C (0x100DF660)
    static LevelManager* instance();

    // 0x10286AB0: a player spawn set, type 1 (the commander's, +0x9C) or else the player's (+0x94)
    void spawnSet(i32 type, OBJ* spawn);

    // +0x94 / +0x9C: the spawn's object, null for none
    OBJ* spawn(i32 type) const { return type == 1 ? spawnCommander_ : spawnPlayer_; }

    // 0x10286B50: the struct's lists kept (+0x34..), then each type's spawn picked from them
    // (0x102869D0, 0x102868F0: in single player one draw of the gamecode's generator for a list
    // that isn't empty)
    void structSet(const LevelManager_Struct& s);

private:
    LevelManager_Struct struct_;
    OBJ* spawnPlayer_ = nullptr;     // +0x94 (an object reference, +0x98 its id)
    OBJ* spawnCommander_ = nullptr;  // +0x9C (+0xA0)
};

}  // namespace rabbids
