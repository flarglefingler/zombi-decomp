#include "Overlay/BuildInfo.h"

#include "overlay/build_info_generated.h"  // the build directory's, from build_info.cmake

namespace Host::Overlay {

std::string buildInfo() {
    std::string s = std::string(ZD_BUILD_COMMIT) + " " + ZD_BUILD_DATE;
    if (ZD_BUILD_DIRTY) s += " +changes";
    return s;
}

}  // namespace Host::Overlay
