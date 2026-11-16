#include "rabbids/flow/flow_log.h"

namespace rabbids {

namespace {
std::vector<FlowEvent>& events() {
    static std::vector<FlowEvent> e;
    return e;
}
}  // namespace

void zd_FlowLogAdd(const FlowEvent& event) {
    // (bounded: a session whose tool never takes them)
    if (events().size() < 8192) events().push_back(event);
}

std::vector<FlowEvent> zd_FlowLogTake() {
    std::vector<FlowEvent> e = std::move(events());
    events().clear();
    return e;
}

}  // namespace rabbids
