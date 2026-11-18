#pragma once

// NavChecks (header): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   nav_edge_check.h              (no class of its own)
//   nav_nmob_check.h              (no class of its own)

namespace Host::Tools {

// zd_nav --edge-golden-check <file>: the segment links' geometry (Pilot/EdgeLinkBuilder.h and the
// kernels under it) against the numbers ZOMBI.exe's own code makes of the same inputs
// (tools/pilot_edge_golden.py)
int edgeGoldenCheck(const char* path);

}  // namespace Host::Tools

namespace Host::Tools {
int nmobCheck();
}
