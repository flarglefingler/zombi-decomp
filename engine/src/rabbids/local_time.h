#pragma once

#include "gear/types.h"

// The local time as the DLL reads it from the C runtime (0x103019D0: _time64, _localtime64), which
// the characters manager's reset reseeds the gamecode's random generator with (its tm_sec). The tools
// can fix the second (zd_RabbidsTools::zd_LocalSecondSet, abi/tools.h) so a run is reproducible;
// otherwise it's the clock's (docs/deviations.md, tools only).
namespace rabbids {

// tm_sec of the local time now, or the second the tools set
i32 zd_LocalSecond();

// The tools' second (-1: the clock's)
void zd_LocalSecondSet(i32 second);

}  // namespace rabbids
