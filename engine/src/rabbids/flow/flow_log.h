#pragma once

#include <vector>

#include "abi/tools.h"

// Tools only (docs/deviations.md #7): the game flow's states and events, the sequences' completions
// and the missions' changes as the gamecode makes them, which ZOMBI --headless --flow, --seq and --missions
// print (abi/tools.h, zd_RabbidsTools::zd_FlowEventsGet). The original has no such record.
namespace rabbids {

void zd_FlowLogAdd(const zd_FlowEvent& event);

// A minimap's event (zd_FlowEvent::kMinimap)
inline void zd_MinimapLog(i32 a, zd_OBJ* object = nullptr, i32 b = 0, i32 c = 0) {
    zd_FlowEvent e;
    e.kind = zd_FlowEvent::kMinimap;
    e.a = a;
    e.b = b;
    e.c = c;
    e.object = object;
    zd_FlowLogAdd(e);
}

// A scanner's event (zd_FlowEvent::kScanner)
inline void zd_ScannerLog(i32 a, zd_OBJ* object = nullptr, i32 b = 0, i32 c = 0) {
    zd_FlowEvent e;
    e.kind = zd_FlowEvent::kScanner;
    e.a = a;
    e.b = b;
    e.c = c;
    e.object = object;
    zd_FlowLogAdd(e);
}

// The events since the last call
std::vector<zd_FlowEvent> zd_FlowLogTake();

}  // namespace rabbids
