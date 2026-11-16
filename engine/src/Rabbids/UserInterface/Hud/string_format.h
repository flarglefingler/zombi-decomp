#pragma once

#include <string>

#include "Gear/Core/Types.h"

// 0x102FDC20: the gamecode's formatting of an event's argument, _vsnwprintf_s(buffer, size, count,
// format, ...) on a copy of the wide format (0x102FDAF0): at most `count` characters are kept (the
// CRT's helper writes count + 1, then puts the terminator at `count`), so "%f" of 0.89899 into
// (8, 7) is "0.89899". The formats the HUD's callers pass: "%d" and "%f" (L"%d" 0x10319260, L"%f"
// 0x10329294). [I] The host's printf stands in for the CRT's (the same digits for these values);
// the result is UTF-8 (docs/deviations.md T35 (2)).
namespace Rabbids {

std::string formatW(size_t size, size_t count, const char* format, ...);

}  // namespace Rabbids
