// The build the overlay names in its first line: the commit stamp the build directory generated.
#include "Overlay/BuildInfo.h"

#include "overlay/build_info_generated.h"  // the build directory's, from build_info.cmake

namespace Host::Overlay {

std::string buildInfo() {
    std::string info = std::string(ZD_BUILD_COMMIT) + " " + ZD_BUILD_DATE;
    if (ZD_BUILD_DIRTY) info += " +changes";
    return info;
}

}  // namespace Host::Overlay
