// Tools only, not in the original DLL: the rabbidsToolsGet export (Abi/Inspection.h), which ZOMBI's headless mode and
// window use to stand in for the game flow and to show the gamecode's state. The class behind it is Inspection/Tools.h;
// its members are in this folder (what the tools read) and in TestSupport/ (the fixtures the check scripts set).

#include "Rabbids/Inspection/Tools.h"

namespace Rabbids::Inspection {

namespace {

// The one Tools object the export hands out
Tools tools;

}  // namespace

}  // namespace Rabbids::Inspection

extern "C" __attribute__((visibility("default"))) RabbidsTools* rabbidsToolsGet() {
    return &Rabbids::Inspection::tools;
}
