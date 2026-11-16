#pragma once

namespace Host::Tools {

// zd_physics <Data> --motion-ccd-check <file>: the CCD's routines against the exe's. Each line of the
// file (tools/motion_ccd_golden.txt, made by tools/motion_ccd_golden.py) is one case run through
// ZOMBI.exe's own code under an x86 emulator on invented bodies and shapes: `row` the CCD
// constraint's rows (0x937120), `ctor` its points and normal in the bodies' frames (0x918AD0),
// `rs` / `rc` a sphere or a capsule contact query against a sphere or a capsule (0x8C6C60 /
// 0x8C6EC0). The engine's code runs on the same input and every word the exe wrote must match to the
// bit. Returns 1 on any difference.
int motionCcdCheck(const char* file);

// zd_physics <Data> --motion-ccd-world: a capsule or a sphere shot at 40 or 80 m/s at a thin wall (a 1 cm
// box, a two-triangle plane) in a library world, with the CCD flag on its shape and without: flagged
// it is held at the wall, not it passes through (the substep moves it 0.33 m)
int motionCcdWorld();

}  // namespace Host::Tools
