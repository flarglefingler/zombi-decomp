#include "rabbids/vfx/gore_log.h"

namespace rabbids {

namespace {
std::vector<zd_GoreEvent>& events() {
    static std::vector<zd_GoreEvent> e;
    return e;
}
}  // namespace

void zd_GoreLogAdd(const zd_GoreEvent& event) {
    // (bounded: a session without ZOMBI --headless --gore never takes them)
    if (events().size() >= 4096) return;
    zd_GoreEvent captured = event;
    if (captured.object) captured.objectSerial = captured.object->zd_DebugSerialGet();
    events().push_back(captured);
}

std::vector<zd_GoreEvent> zd_GoreLogTake() {
    std::vector<zd_GoreEvent> e = std::move(events());
    events().clear();
    return e;
}

}  // namespace rabbids
