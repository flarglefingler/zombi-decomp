#pragma once

#include "abi/handles.h"

namespace net {
i64 NET_GetNodeCount(zd_MDF* network);
zd_OBJ* NET_NodeGetObj(zd_MDF* network, i64 rank);
void NET_NodeGetPos(zd_MDF* network, i64 rank, core::Vec3* out);
i64 NET_ShortPathDijkstra(zd_MDF* network, i32* out, i64 capacity, i64 options, i64 start, i64 end);
}  // namespace net
