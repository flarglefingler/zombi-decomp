#pragma once

#include <vector>

#include "Abi/Inspection.h"

// Tools only (docs/deviations.md #7): the game flow's states and events, the sequences' completions
// and the missions' changes as the gamecode makes them, which ZOMBI --headless --flow, --seq and --missions
// print (Abi/Inspection.h, RabbidsTools::flowEventsGet). The original has no such record.
namespace Rabbids {

void flowLogAdd(const FlowEvent& event);

// A minimap's event (FlowEvent::kMinimap)
inline void minimapLog(i32 a, OBJ* object = nullptr, i32 b = 0, i32 c = 0) {
    FlowEvent e;
    e.kind = FlowEvent::kMinimap;
    e.a = a;
    e.b = b;
    e.c = c;
    e.object = object;
    flowLogAdd(e);
}

// A scanner's event (FlowEvent::kScanner)
inline void scannerLog(i32 a, OBJ* object = nullptr, i32 b = 0, i32 c = 0) {
    FlowEvent e;
    e.kind = FlowEvent::kScanner;
    e.a = a;
    e.b = b;
    e.c = c;
    e.object = object;
    flowLogAdd(e);
}

// The events since the last call
std::vector<FlowEvent> flowLogTake();

}  // namespace Rabbids
