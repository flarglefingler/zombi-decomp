#include "rabbids/managers/score_manager.h"

#include <cstdlib>

#include "rabbids/dialog/dialog_manager.h"
#include "rabbids/managers/ai_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/random.h"

namespace rabbids {

ScoreManager::ScoreManager(const reflx::View& values) {
    // 0x102A83A0: the AI manager's +0x64 (the table at +0x64..+0x6C emptied)
    deathDialogProba_ = values.f32Field("m_DeathDialogProba").value_or(0.0f);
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

void ScoreManager::deathDialog() {
    // 0x102A8290: the random table's next value (DAT_10397CA0[DAT_10399CA0++ & 0x7FF]) below the
    // probability
    const f32 draw = g_zd_RandomTable.next();
    if (!(draw < deathDialogProba_)) return;
    // The players list's slot 0 (0x102DBCF0(0)) and its game player's score (0x1019A170: +0x458).
    // [I] Without a player the DLL reads +0x458 of null; 0 here
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;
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
