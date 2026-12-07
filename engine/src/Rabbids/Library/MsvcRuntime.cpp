#include "Rabbids/Library/MsvcRuntime.h"

#include <ctime>

#include "Gear/Core/Portable.h"

// The local clock's second the gamecode reads from the C runtime (the other half of MsvcRuntime.h; the
// header says what the rest of the file's family holds).
// Was: LocalTime.cpp

namespace Rabbids {

namespace {
i32 g_second = -1;  // the tools' fixed second (-1: the clock's)
}  // namespace

i32 localSecond() {
    if (g_second >= 0) return g_second;

    // 0x103019D0: _time64, _localtime64, tm_sec
    const std::time_t now = std::time(nullptr);
    std::tm localTime{};
    Gear::localTimeOf(now, localTime);

    return localTime.tm_sec;
}

void localSecondSet(i32 second) { g_second = second; }

}  // namespace Rabbids
