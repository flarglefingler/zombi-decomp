#pragma once

namespace tools {

// zd_dump --check-render-sort <file>: the view's list sort (k3d/render_list.h, 0x4A6BA0) on the keys of
// each line of tools/render_sort_golden.txt (made by the exe's own routines under an emulator,
// tools/render_sort_golden.py), compared with the order the exe left them in.
int renderSortCheck(const char* path);

}  // namespace tools
