#include "Rabbids/Library/MsvcRuntime.h"

#include <ctime>

// MsvcRuntime (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   LocalTime.cpp                      (no class of its own)

namespace Rabbids {

namespace {
i32 g_second = -1;
}  // namespace

i32 localSecond() {
    if (g_second >= 0) return g_second;

    // 0x103019D0: _time64, _localtime64, tm_sec
    const std::time_t now = std::time(nullptr);
    std::tm t{};
    localtime_r(&now, &t);

    return t.tm_sec;
}

void localSecondSet(i32 second) { g_second = second; }

}  // namespace Rabbids
