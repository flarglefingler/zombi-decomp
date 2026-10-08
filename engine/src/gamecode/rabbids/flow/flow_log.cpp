#include "rabbids/flow/flow_log.h"

namespace rabbids {

namespace {
std::vector<zd_FlowEvent>& events() {
    static std::vector<zd_FlowEvent> e;
    return e;
}
}  // namespace

void zd_FlowLogAdd(const zd_FlowEvent& event) {
    // (bounded: a session whose tool never takes them)
    if (events().size() < 8192) events().push_back(event);
}

std::vector<zd_FlowEvent> zd_FlowLogTake() {
    std::vector<zd_FlowEvent> e = std::move(events());
    events().clear();
    return e;
}

}  // namespace rabbids
