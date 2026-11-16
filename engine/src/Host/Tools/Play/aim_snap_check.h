#pragma once

#include <string>

namespace Host::Tools {

class PlayerSession;

// ZOMBI --headless --check-aim-snap <golden file>: the engine's CAM_View3Dto2D and CAM_View2Dto3D (Camera/View.h) and
// the gamecode's aim-assist snap vector (rabbids::AimingHelper, 0x102B2750) on the cases tools/aim_snap_golden.py
// made by running the exe's natives (0x649DF0, 0x649D10) and the DLL's snap vector under an x86 emulator, and
// compares every number (the projections within a few units in the last place, the snap's angles within 1e-5 rad:
// the exe's scale is the f32 of a double tangent, the DLL's acos its runtime's). Prints a line a kind and returns
// 0, or 1 when a case differs.
int aimSnapCheck(PlayerSession& session, const std::string& goldenFile);

}  // namespace Host::Tools
