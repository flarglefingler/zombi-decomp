#pragma once

#include "Gear/Core/Types.h"

// Where FIRe may break a line of text (docs/formats/fire.md 4): the character-pair classes of the
// exe's line breaker, 0xB50840 (the first look for a break), 0xB509F0 (every later one), with the
// scripts' tests 0xB028D0, 0xB02A10, the East Asian rules 0xB506E0, 0xB50970 and their sorted
// tables (0xD0A540..0xD0A8B0, read off the exe).
namespace LyN::FIRe {

// 0xB50840: whether a line may break between `c` and the character after it (0 at a line's end)
// for the first search, which also takes a tab as a break
bool breakFirstSearch(char32_t c, char32_t next);

// 0xB509F0: the same for every later search. `complex` is the language code of the field's font
// (0xB17D10: byte 3 of its DefineFont3, 0 = none) being nonzero: then a space after the pair
// also breaks it (a break before a space), and the East Asian and Arabic classes apply
bool breakBetween(char32_t c, char32_t next, bool complex);

}  // namespace LyN::FIRe
