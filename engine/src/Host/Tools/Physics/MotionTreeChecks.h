#pragma once

// MotionTreeChecks (header): the golden check of zd_physics for the MOTION library's broadphase k-d tree
// (MotionLibrary/Collision/KdTree*), against the exe's own tree (tools/motion_tree_golden.py: the exe's code run under
// an x86 emulator, outside the repository).

namespace Host::Tools {

// zd_physics <Data> --motion-tree-check <file>: each scenario of the file (a line `T` starts one) makes the same
// proxies join, move and leave the engine's tree as the exe's, updates it at the same steps and walks it with the same
// boxes and segments. After each update the hash of the tree's words (its nodes, their lists in order, the cells'
// boxes and the items' links) must be the exe's, and each walk must give the same proxies in the same order. Returns
// 1 on any difference.
int motionTreeCheck(const char* file);

}  // namespace Host::Tools
