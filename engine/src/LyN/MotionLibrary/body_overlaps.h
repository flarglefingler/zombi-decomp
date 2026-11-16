#pragma once

#include <vector>

#include "Gear/Core/Types.h"

// A body's overlaps as the library lists them (0x878AB0 -> 0x8E5030 -> 0x9039A0, 0x10 bytes each;
// docs/formats/motion_library.md 8.5): one per overlap record in its ring, from the head, which
// the engine gathers each substep for its zones (docs/formats/motion.md 4.8).
namespace LyN::MotionLibrary {

class Body;

struct BodyOverlap {
    Body* body = nullptr;   // +0: the body asked about
    Body* other = nullptr;  // +4: the record's other body
    u32 state = 0;          // +8: the record's (OverlapRecord::State)
    u32 pairs = 0;          // +0xC: its shape pairs' count
};

// 0x8E5030: the body's records from its ring's head appended to `out`; the number appended. (The
// exe writes at most what the caller's buffer holds and returns the full count; the engine then
// grows its buffer and asks again, 0x799DB0, so it gets these entries.)
u32 bodyOverlaps(const Body& body, std::vector<BodyOverlap>& out);

}  // namespace LyN::MotionLibrary
