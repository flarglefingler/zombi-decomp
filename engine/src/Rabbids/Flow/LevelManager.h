#pragma once

#include <vector>
#include <array>

#include "Abi/AiModel.h"
#include "Abi/Handles.h"
#include "Rabbids/Reflection/Reflection.h"
#include "Rabbids/Audio/SoundPlayers.h"

// LevelManager.h: four small managers of the kit world, each an ai::Model the AI manager holds.
// LevelManager keeps the level's player and commander spawns (LevelManager_Struct is its reflected lists), CheckPoint
// is the object that moves the player spawn to the zone a player stands in, OutgameManager runs the front end's camera
// events and its menu sounds, and ScoreManager adds the score's events to the player's score and plays the Prepper's
// remark after a death.
//
// Was: level_manager.h, check_point.h, outgame_manager.h, score_manager.h
// Specified by: docs/gameplay/flow/streaming.md 5, docs/gameplay/flow/death.md, docs/gameplay/score.md.

namespace Rabbids {

// rabbids::LevelManager (Mng_Level.obj in _kit_interne; hash 0xA8FB9C40, 0xA8 bytes; registration
// 0x10286D50, constructor 0x10286660): the level's player spawns, which the rabbids::MapOverwriter of
// the session's map sets (its m_LevelManager_Struct, 0x10286B50) and a rabbids::MapOverwriter_PlayerStart
// overrides (0x10286AB0); the game flow's start (state 0x13) places the players there
// (docs/gameplay/flow/streaming.md 5). The checkpoints (rabbids::CheckPoint, 0x10286F70) are the objects that set its player spawn (Flow/LevelManager.h).
// rabbids::LevelManager_Struct: the spawns' lists (+0 m_Spawns_Player, +0x10 m_Spawns_Commander,
// +0x20 / +0x30 the deathmatch ones), object keys (0 for an empty slot)
struct LevelManager_Struct {
    std::vector<u32> spawnsPlayer, spawnsCommander, spawnsPlayerDeathmatch, spawnsCommanderDeathmatch;
    LevelManager_Struct() = default;
    explicit LevelManager_Struct(const reflx::View& values);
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
    void structSet(const LevelManager_Struct& lists);

private:
    LevelManager_Struct struct_;
    OBJ* spawnPlayer_ = nullptr;     // +0x94 (an object reference, +0x98 its id)
    OBJ* spawnCommander_ = nullptr;  // +0x9C (+0xA0)
};

// rabbids::CheckPoint (hash 0x043F5EEF, size 0x30, registration 0x10287140, constructor 0x10287110,
// vtable 0x10348400; the 140 LD_Checkpoint*.obj of the mission and revisit worlds, each a zone of the
// level): while a game player stands in one of its object's zones, the level manager's player spawn
// (+0x94, the object the flow places the players at) is this object. It has no fields.
// docs/gameplay/flow/streaming.md 5.
class CheckPoint final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::CheckPoint";

    explicit CheckPoint(const reflx::View&) {}

    // vt+0x1C (0x10286F70, not AIRoot's): unless this object is the player spawn already, each
    // active game player's actor position (0x102DB660, up to 4) is tested against the object's
    // applied zones (ZDE_OverlapBvPos, the ZDE modifiers OBJ_MDFGet 0x13); the first hit makes the
    // object the level manager's player spawn (0x1000B810 on its +0x94)
    void update(f32 dt) override;
};

// Mng_Outgame.obj, class hash E50318E2, registration 0x102EECA0.
// The reflected event objects drive the outgame cameras; its own sound kit
// supplies the menu input cues (0x100099F0).
class OutgameManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::OutgameManager";
    explicit OutgameManager(const reflx::View& values);
    ~OutgameManager() override;

    static OutgameManager* instance();
    void reset() override;      // 0x102EEAC0
    void init() override;       // 0x102EEC20
    void update(f32) override;  // 0x102EEB80

    bool transition(i32 which);  // 0x102EE8D0
    void sound(i32 item);        // 0x100099F0 -> 0x1003A180

private:
    void eventStart(u32 key);  // 0x102EE840
    void eventStop();          // 0x102EEA30

    std::array<u32, 8> transitions_{};
    std::array<u32, 5> fixedCameras_{};
    u32 fonts_ = 0;
    OBJ* currentObject_ = nullptr;
    MDF* currentEvent_ = nullptr;
    bool transitionPending_ = false;
    bool fixedPending_ = true;
    i32 fixedIndex_ = 0;
    SoundKitPlayer sounds_;
};

// rabbids::ScoreManager (Mng_Score.obj in _kit_interne; hash 0xDBC154B8, size 0x70, registration
// 0x102A84C0, constructor 0x102A83A0, vtable 0x1034A578; base rabbids::AIMng; the AI manager's
// +0x64): the score's tuning and the Prepper's remark a second after the player dies. Its object's
// text modifier holds PlayerDeath_PrepperDial.txd. Mirrored: the death's remark (0x102A8290), the
// score's events (m_ScoreIncreasePerEvents, +0x30: 0x102A80E0, docs/gameplay/score.md) and the fields
// they read, and the former survivors' thresholds (+0x54, +0x58) the player zombie spawner reads.
// docs/gameplay/flow/death.md.
class ScoreManager final : public ai::Model {
public:
    static constexpr const char* kClassName = "rabbids::ScoreManager";

    explicit ScoreManager(const reflx::View& values);
    ~ScoreManager() override;

    // 0x102A8290 (the player's dead update, 0x100DDCC0, a second after the death): with the
    // random table's next value below m_DeathDialogProba, the m_DeathDialogs entry with the highest
    // m_ScoreToReach not above the game player's score (+0x458) plays its m_TxdRank, sub-entry the
    // generator's next modulo its m_TxdSubRankCount, from file 0 of this object's text modifier at
    // priority 3 (DialogManager 0x10298830)
    void deathDialog();

    // The score's events (m_ScoreIncreasePerEvents' entries, 100 10 50 150 150 50 100 50 50 in the
    // data): 0 an objective, 1 an infected killed, 2 a special one, 3 a manhole opened, 4 a CCTV hub
    // hacked, 5 a weapon upgrade, 6 new gear, 7 a former survivor's zombie killed, 8 a weapon skill's
    // level gained (the game manual's MY ID CARD page lists them)
    enum Event { kObjective, kInfected, kSpecial, kManhole, kHub, kUpgrade, kGear, kFormerSurvivor, kSkillLevel };

    // 0x102A80E0(player, event): (0x101BB530, its result unused) the players list's game player of that
    // index (0x102DBCF0: its slot +0x10C8) its score (0x1019A170, +0x458) plus the event's increase
    // (+0x30 + 4 × event), set (0x1019A8D0); then 0x102A81E0 with the new score: from the players
    // list's +0x1020 the UbiServices' action 1 (0x102DCA50) and the award 0x10 (0x102B12E0), [I] the
    // platform's, not mirrored. The event isn't bounded in the DLL; past the nine, nothing here
    void award(i32 player, i32 event);

    // 0x102A8160(player, points): the same award with the points given instead of an event's (the
    // objectives' m_ScoreReward at their validation 0x102E71B0, Exec_AddSurvivorScorePoints
    // 0x1001F420), the 0x102A81E0 test included
    void awardPoints(i32 player, u32 points);
    static ScoreManager* instance();  // 0x10024280: the AI manager's +0x64

    // +0x54 m_MinScoreToSpawnEvolvedZombi / +0x58 m_MinScoreToSpawnSuperZombi: the score at which a dead
    // survivor's zombie comes back evolved / super (0x102373B0, the player zombie spawner)
    u32 minScoreEvolved() const { return minScoreEvolved_; }
    u32 minScoreSuper() const { return minScoreSuper_; }

private:
    // m_DeathDialogs (+0x60: data +0x64, count +0x68), rabbids::ScoreManager::DeathDialogByScore
    struct DeathDialog {
        u32 scoreToReach = 0;  // +0 m_ScoreToReach
        i32 txdRank = 0;       // +4 m_TxdRank
        i32 subCount = 0;      // +8 m_TxdSubRankCount
    };

    std::array<u32, 9> m_ScoreIncreasePerEvents{};  // +0x30 m_ScoreIncreasePerEvents
    u32 minScoreEvolved_ = 0;                       // +0x54
    u32 minScoreSuper_ = 0;                         // +0x58
    f32 m_DeathDialogProba = 0;                     // +0x5C m_DeathDialogProba (rabbids_ScoreManager.rflxi: 1)
    std::vector<DeathDialog> deathDialogs_;
};

}  // namespace Rabbids
