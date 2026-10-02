#include "devconsole/build_info.h"

#include "devconsole/build_info_generated.h"  // the build directory's, from build_info.cmake

namespace devconsole {

std::string buildInfo() {
    std::string s = std::string(ZD_BUILD_COMMIT) + " " + ZD_BUILD_DATE;
    if (ZD_BUILD_DIRTY) s += " +changes";
    return s;
}

}  // namespace devconsole
