#include "Rabbids/Flow/flow_log.h"

namespace Rabbids {

namespace {
std::vector<FlowEvent>& events() {
    static std::vector<FlowEvent> e;
    return e;
}
}  // namespace

void flowLogAdd(const FlowEvent& event) {
    // (bounded: a session whose tool never takes them)
    if (events().size() < 8192) events().push_back(event);
}

std::vector<FlowEvent> flowLogTake() {
    std::vector<FlowEvent> e = std::move(events());
    events().clear();
    return e;
}

}  // namespace Rabbids
