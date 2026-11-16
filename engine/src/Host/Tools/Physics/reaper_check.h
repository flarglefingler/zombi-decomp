#pragma once

namespace tools {

// zd_physics --reaper-check <file>: the mesh reaper (CollisionObject/Reaper.h) and the collision mesh's edge adjacency
// against the exe's own (tools/reaper_golden.py).
int reaperCheck(const char* file);

}  // namespace tools
