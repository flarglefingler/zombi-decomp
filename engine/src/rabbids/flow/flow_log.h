#pragma once

#include <vector>

#include "abi/tools.h"

// Tools only (docs/deviations.md #7): the game flow's states and events, the sequences' completions
// and the missions' changes as the gamecode makes them, which ZOMBI --headless --flow, --seq and --missions
// print (abi/tools.h, RabbidsTools::flowEventsGet). The original has no such record.
namespace rabbids {

void zd_FlowLogAdd(const FlowEvent& event);

// A minimap's event (FlowEvent::kMinimap)
inline void zd_MinimapLog(i32 a, OBJ* object = nullptr, i32 b = 0, i32 c = 0) {
    FlowEvent e;
    e.kind = FlowEvent::kMinimap;
    e.a = a;
    e.b = b;
    e.c = c;
    e.object = object;
    zd_FlowLogAdd(e);
}

// A scanner's event (FlowEvent::kScanner)
inline void zd_ScannerLog(i32 a, OBJ* object = nullptr, i32 b = 0, i32 c = 0) {
    FlowEvent e;
    e.kind = FlowEvent::kScanner;
    e.a = a;
    e.b = b;
    e.c = c;
    e.object = object;
    zd_FlowLogAdd(e);
}

// The events since the last call
std::vector<FlowEvent> zd_FlowLogTake();

}  // namespace rabbids
