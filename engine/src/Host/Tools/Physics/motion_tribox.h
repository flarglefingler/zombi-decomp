#pragma once

namespace Host::Tools {
// zd_physics <Data> --motion-tribox-check <file>: the library's triangle-against-box overlap test
// (0x8CD280, MotionLibrary/Collision/overlap_triangle_box.h) against the exe's own answers
// (tools/motion_tribox_golden.py).
int motionTriboxCheck(const char* path);
}  // namespace Host::Tools
