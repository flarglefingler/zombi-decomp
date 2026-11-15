#include "rabbids/flow/game_flow.h"

#include <utility>

#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"

namespace rabbids {

void zd_GameFlow::rebirthRuleSet(i32 rule) {
    // 0x102439D0 -> 0x101A0BA0. Survival keeps its rule; unknown numbers leave it alone.
    const Universe* universe = Universe::instance();
    if (universe && universe->saves().survivorMode()) return;
    switch (rule) {
        case 1:
            rule_ = 0x75;
            break;
        case 2:
            rule_ = 0xA3;
            break;
        case 3:
            rule_ = 0x2F;
            break;
        case 4:
            rule_ = 0x4F;
            break;
        default:
            break;
    }
}

void zd_GameFlow::rebirthOverrideSet(i32 mapId, const KeyByMission& states) {
    // 0x101A0BD0 copies the KeyByMission to +0xBC, then its EnumRef to +0xB4.
    rebirthStates_ = states;
    rebirthMapId_ = mapId;
}

void zd_GameFlow::deathTriggersSet(std::vector<ai::Trigger> triggers) {
    // 0x101A0B70: Survival keeps its existing death triggers.
    const Universe* universe = Universe::instance();
    if (universe && universe->saves().survivorMode()) return;
    deathTriggers_ = std::move(triggers);
}

void zd_GameFlow::specificRebirthCancel() {
    // 0x1019CB80 always clears the map/state override; 0x1019CB20 only resets the rule/triggers
    // outside Survival. The inventory calls this when the confiscated backpack is recovered.
    rebirthStates_ = {};
    rebirthMapId_ = 0;
    const Universe* universe = Universe::instance();
    if (universe && universe->saves().survivorMode()) return;
    rule_ = 0x6F;
    deathTriggers_.clear();
}

}  // namespace rabbids
