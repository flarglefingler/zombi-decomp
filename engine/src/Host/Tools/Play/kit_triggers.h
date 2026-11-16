#pragma once

#include "BigFile/Archive.h"

namespace Host::Tools {

class PlayerSession;

// ZOMBI --headless --kit-triggers: every shipped sound kit's four serialized triggers (docs/formats/
// sound.md, Sound kits), the class and the method each names, and whether the gamecode registered
// that method with the class registrator (the exe's `0x7AC550` loads them as `ai::Trigger`s, whose
// call `0x700CD0` finds the method by those two hashes). Prints a table and returns 0, or 1 when a
// method the shipped kits name isn't registered.
int kitTriggerCensus(const LyN::BigFile::Library& library, PlayerSession& session);

}  // namespace Host::Tools
