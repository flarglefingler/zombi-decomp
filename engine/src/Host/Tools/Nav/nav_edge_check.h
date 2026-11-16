#pragma once

namespace tools {
// zd_nav --edge-golden-check <file>: the segment links' geometry (Pilot/edge_link_geometry.h and the
// kernels under it) against the numbers ZOMBI.exe's own code makes of the same inputs
// (tools/pilot_edge_golden.py)
int edgeGoldenCheck(const char* path);
}  // namespace tools
