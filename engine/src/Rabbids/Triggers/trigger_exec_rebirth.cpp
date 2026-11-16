#include "Rabbids/Triggers/trigger_exec.h"

#include <utility>

#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Triggers/methods.h"

namespace sharedLib::exec {

i32 setSpecificRebirthRule(ai::Model* instance, const reflx::MethodParams* params) {
    // 0x10022910, decoded by 0x1001A700: rule, death execs, optional map/state table.
    const reflx::View* view = rabbids::methodParams(params);
    if (!view) return 0;
    auto* flow = rabbids::GameFlow::instance();
    if (!flow) return 1;
    flow->rebirthRuleSet(view->i32Field("m_SpecificRebirthRule").value_or(0));
    std::vector<ai::Trigger> triggers;
    for (size_t i = 0; i < view->arraySize("m_ExecutionTriggers"); ++i) {
        ai::Trigger trigger(view->element("m_ExecutionTriggers", i));
        trigger.bind(instance ? instance->modifier : nullptr);
        triggers.push_back(std::move(trigger));
    }

    flow->deathTriggersSet(std::move(triggers));
    const i32 map = rabbids::enumValue(*view, "m_RebirthMapId");
    const rabbids::KeyByMission states(view->structField("m_RebirthWogByMission"));
    if (map && !states.keys.empty()) flow->rebirthOverrideSet(map, states);

    return 1;
}

i32 cancelSpecificRebirthRule(ai::Model*, const reflx::MethodParams*) {
    // 0x1001F4B0 -> 0x1019CB80, no parameters.
    if (auto* flow = rabbids::GameFlow::instance()) flow->specificRebirthCancel();
    return 1;
}

}  // namespace sharedLib::exec
