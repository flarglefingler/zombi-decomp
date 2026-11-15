// sharedLib::TriggerExec's exec on the survivor's score (docs/gameplay/score.md 4).
#include "rabbids/managers/score_manager.h"
#include "rabbids/scripts/methods.h"
#include "rabbids/scripts/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

i32 addSurvivorScorePoints(ai::Model*, const reflx::zd_MethodParams* p) {
    // 0x1001F420 (sharedLib::TriggerExec::SurvivorScorePointsParam, class 0xBA5369FF, whose first word
    // 0x1001A770 reads): the points; the save manager read first (0x101BB530, its result unused),
    // then the game player 0 given them (0x102A8160(0, points)); 1, 0 without parameters.
    // (From the SCR stock, 0xA423B612: its word 0 the points. No shipped trigger or script calls it:
    // docs/formats/census.md)
    u32 points = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        points = stockWord(stock, 0);
    } else if (const reflx::View* v = methodParams(p)) {
        points = v->u32Field("m_Points").value_or(0);
    } else {
        return 0;
    }

    if (ScoreManager* score = ScoreManager::instance()) score->awardPoints(0, points);
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
