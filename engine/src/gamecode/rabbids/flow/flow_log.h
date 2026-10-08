#pragma once

#include <vector>

#include "abi/tools.h"

// Tools only (docs/deviations.md #7): the game flow's states and events, the sequences' completions
// and the missions' changes as the gamecode makes them, which zd_player --flow, --seq and --missions
// print (abi/tools.h, zd_RabbidsTools::zd_FlowEventsGet). The original has no such record.
namespace rabbids {

void zd_FlowLogAdd(const zd_FlowEvent& event);
// The events since the last call
std::vector<zd_FlowEvent> zd_FlowLogTake();

}  // namespace rabbids
