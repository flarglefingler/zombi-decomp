#pragma once

#include <vector>

#include "abi/tools.h"

// Tools only (docs/deviations.md #7): the effects' events as the gamecode makes them (an effect
// spawned, an effect object's state changes and its destruction), which ZOMBI --headless --gore prints
// (abi/tools.h, zd_RabbidsTools::zd_GoreEventsGet). The original has no such record.
namespace rabbids {

void zd_GoreLogAdd(const zd_GoreEvent& event);

// The events since the last call
std::vector<zd_GoreEvent> zd_GoreLogTake();

}  // namespace rabbids
