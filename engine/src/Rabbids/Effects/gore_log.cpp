#include "Rabbids/Effects/gore_log.h"

namespace Rabbids {

namespace {
std::vector<GoreEvent>& events() {
    static std::vector<GoreEvent> e;
    return e;
}
}  // namespace

void goreLogAdd(const GoreEvent& event) {
    // (bounded: a session without ZOMBI --headless --gore never takes them)
    if (events().size() >= 4096) return;
    GoreEvent captured = event;
    if (captured.object) captured.objectSerial = captured.object->debugSerialGet();
    events().push_back(captured);
}

std::vector<GoreEvent> goreLogTake() {
    std::vector<GoreEvent> e = std::move(events());
    events().clear();
    return e;
}

}  // namespace Rabbids
