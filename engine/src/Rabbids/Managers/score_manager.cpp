#include "Rabbids/Managers/score_manager.h"
#include "Rabbids/Managers/achievement_manager.h"

#include <cstdlib>

#include "Rabbids/UserInterface/Dialogue/dialog_manager.h"
#include "Rabbids/Managers/ai_manager.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

ScoreManager::ScoreManager(const reflx::View& values) {
    // 0x102A83A0: the AI manager's +0x64 (the table at +0x64..+0x6C emptied)
    m_DeathDialogProba = values.f32Field("m_DeathDialogProba").value_or(0.0f);
    minScoreEvolved_ = values.u32Field("m_MinScoreToSpawnEvolvedZombi").value_or(0);
    minScoreSuper_ = values.u32Field("m_MinScoreToSpawnSuperZombi").value_or(0);
    for (size_t i = 0; i < m_ScoreIncreasePerEvents.size(); i++)
        m_ScoreIncreasePerEvents[i] = values.keyElement("m_ScoreIncreasePerEvents", i).value_or(0);  // (packed u32s)
    for (size_t i = 0, n = values.arraySize("m_DeathDialogs"); i < n; i++) {
        const reflx::View e = values.element("m_DeathDialogs", i);
        DeathDialog d;
        d.scoreToReach = e.u32Field("m_ScoreToReach").value_or(0);
        d.txdRank = e.i32Field("m_TxdRank").value_or(0);
        d.subCount = e.i32Field("m_TxdSubRankCount").value_or(0);
        deathDialogs_.push_back(d);
    }

    if (AIManager* m = AIManager::instance()) m->scoreSet(this);
}

ScoreManager::~ScoreManager() {
    if (AIManager* m = AIManager::instance(); m && m->score() == this) m->scoreSet(nullptr);
}

ScoreManager* ScoreManager::instance() {
    // 0x10024280
    const AIManager* m = AIManager::instance();
    return m ? m->score() : nullptr;
}

void ScoreManager::award(i32 player, i32 event) {
    // 0x102A80E0
    if (event < 0 || i32(m_ScoreIncreasePerEvents.size()) <= event) return;
    awardPoints(player, m_ScoreIncreasePerEvents[size_t(event)]);
}

void ScoreManager::awardPoints(i32 player, u32 points) {
    // 0x102A8160 (the body of 0x102A80E0 with the points given: the objectives' rewards, the script)
    PlayerManager* pm = PlayerManager::instance();
    Player* gp = pm ? pm->player(u32(player)) : nullptr;  // 0x102DBCF0, +0x10C8 + 8 × player
    if (!gp) return;  // ([I] the DLL reads and writes +0x458 of null)
    gp->score = gp->score + points;  // 0x1019A170, 0x1019A8D0

    // 0x102A81E0: threshold comes from PlayerManager +0x1020.
    if (gp->score >= pm->scoreToBite())
        if (AchievementManager* manager = AchievementManager::instance()) manager->award(16);
}

void ScoreManager::deathDialog() {
    // 0x102A8290: the random table's next value (DAT_10397CA0[DAT_10399CA0++ & 0x7FF]) below the
    // probability
    const f32 draw = g_zd_RandomTable.next();
    if (!(draw < m_DeathDialogProba)) return;

    // The players list's slot 0 (0x102DBCF0(0)) and its game player's score (0x1019A170: +0x458).
    // [I] Without a player the DLL reads +0x458 of null; 0 here
    const PlayerManager* pm = PlayerManager::instance();
    const Player* player = pm ? pm->player(0) : nullptr;
    const u32 score = player ? player->score : 0;

    // The entry with the highest threshold not above the score (the last of equal ones)
    const DeathDialog* pick = nullptr;
    u32 best = 0;
    for (const DeathDialog& d : deathDialogs_)
        if (d.scoreToReach <= score && best <= d.scoreToReach) {
            pick = &d;
            best = d.scoreToReach;
        }
    if (!pick) return;

    // The generator's next (DAT_1035C010) modulo |the count| ([I] a count of 0 divides by zero in
    // the DLL: none in the data)
    const i32 count = std::abs(pick->subCount);
    const i32 sub = count ? i32(g_zd_Random.step()) % count : 0;
    if (DialogManager* dm = DialogManager::instance()) dm->ownerPlay(object, 0, false, pick->txdRank, sub, 3);
}

}  // namespace rabbids
