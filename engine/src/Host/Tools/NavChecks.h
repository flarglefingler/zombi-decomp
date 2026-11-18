#pragma once

// NavChecks: the two checks of zd_nav that need no level (docs/formats/nav.md 3): the segment links' geometry against
// the exe's own numbers, and the NMOB's delayed placement.
// Was: nav_edge_check.h, nav_nmob_check.h.

namespace Host::Tools {

// zd_nav --edge-golden-check <file>: the segment links' geometry (Pilot/EdgeLinkBuilder.h and the
// kernels under it) against the numbers ZOMBI.exe's own code makes of the same inputs
// (tools/pilot_edge_golden.py)
int edgeGoldenCheck(const char* path);

}  // namespace Host::Tools

namespace Host::Tools {

// zd_nav --nmob-delay-check: the NMOB's delayed placement (NavigationModifier::DelayedPlacement): the checks' time and
// error thresholds, the comparison of the matrices and the reset. Returns 1 at the first step that differs.
int nmobCheck();

}  // namespace Host::Tools
