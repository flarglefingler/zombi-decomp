#include "rabbids/vfx/gore_log.h"

namespace rabbids {

namespace {
std::vector<GoreEvent>& events() {
    static std::vector<GoreEvent> e;
    return e;
}
}  // namespace

void zd_GoreLogAdd(const GoreEvent& event) {
    // (bounded: a session without ZOMBI --headless --gore never takes them)
    if (events().size() >= 4096) return;
    GoreEvent captured = event;
    if (captured.object) captured.objectSerial = captured.object->debugSerialGet();
    events().push_back(captured);
}

std::vector<GoreEvent> zd_GoreLogTake() {
    std::vector<GoreEvent> e = std::move(events());
    events().clear();
    return e;
}

}  // namespace rabbids
