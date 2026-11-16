#pragma once

#include <vector>

#include "Abi/Inspection.h"

// Tools only (docs/deviations.md #7): the effects' events as the gamecode makes them (an effect
// spawned, an effect object's state changes and its destruction), which ZOMBI --headless --gore prints
// (Abi/Inspection.h, RabbidsTools::goreEventsGet). The original has no such record.
namespace rabbids {

void goreLogAdd(const GoreEvent& event);

// The events since the last call
std::vector<GoreEvent> goreLogTake();

}  // namespace rabbids
