#pragma once

#include "Abi/Handles.h"

namespace LyN::NodeNetwork {
i64 NET_GetNodeCount(MDF* network);
OBJ* NET_NodeGetObj(MDF* network, i64 rank);
void NET_NodeGetPos(MDF* network, i64 rank, Gear::Vec3* out);
i64 NET_ShortPathDijkstra(MDF* network, i32* out, i64 capacity, i64 options, i64 start, i64 end);
}  // namespace LyN::NodeNetwork
