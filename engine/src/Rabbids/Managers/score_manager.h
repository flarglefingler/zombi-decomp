#pragma once

#include <array>
#include <vector>

#include "Abi/ai_model.h"
#include "Rabbids/Reflection/reflection.h"

// rabbids::ScoreManager (Mng_Score.obj in _kit_interne; hash 0xDBC154B8, size 0x70, registration
// 0x102A84C0, constructor 0x102A83A0, vtable 0x1034A578; base rabbids::AIMng; the AI manager's
// +0x64): the score's tuning and the Prepper's remark a second after the player dies. Its object's
// text modifier holds PlayerDeath_PrepperDial.txd. Mirrored: the death's remark (0x102A8290), the
// score's events (m_ScoreIncreasePerEvents, +0x30: 0x102A80E0, docs/gameplay/score.md) and the fields
// they read, and the former survivors' thresholds (+0x54, +0x58) the player zombie spawner reads.
// docs/gameplay/flow/death.md.
namespace rabbids {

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
    u32 minScoreEvolved_ = 0;           // +0x54
    u32 minScoreSuper_ = 0;             // +0x58
    f32 m_DeathDialogProba = 0;          // +0x5C m_DeathDialogProba (rabbids_ScoreManager.rflxi: 1)
    std::vector<DeathDialog> deathDialogs_;
};

}  // namespace rabbids
