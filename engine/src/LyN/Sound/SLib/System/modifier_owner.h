#pragma once

#include "Objects/modifier.h"
#include "Sound/SLib/System/system.h"

namespace LyN::Sound {

// A modifier (a sound kit, the music's) as the switch owner of its instances (SLib's instance +0x14C,
// the owner the switch manager's values are kept for, 0x5CADB0). The exe compares the owner's address
// (0x5CADB0 matches `puVar1[1] == param_3`), which in a long run another object made where a freed
// one had been can come to hold, taking over the freed one's switch values. [I] The host's owner is
// the modifier's identity instead, a number never reused, so a new kit starts at its variables' first
// values and the run's output doesn't ride on the allocator (deviations.md T311). Bit 63 keeps it
// apart from the addresses the other owners (the sound world's emitters, the tools') are.
inline Owner modifierOwner(const LyN::Objects::Modifier* kit) { return kit ? (u64(1) << 63) | kit->identity() : 0; }

}  // namespace LyN::Sound
