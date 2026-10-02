#pragma once

#include <string>

// The build, for the developer console's overlay and window (docs/devconsole.md, The overlay): the
// git commit the source was at when zd_viewer was built (build_info.cmake writes it at every
// build), "a1b2c3d 2026-10-02", with " +changes" when tracked files differed from it.
namespace devconsole {

std::string buildInfo();

}  // namespace devconsole
