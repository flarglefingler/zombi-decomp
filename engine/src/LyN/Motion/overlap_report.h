#pragma once

#include "Gear/Core/Types.h"

// A body's overlap report (0x10 bytes, vtable 0xCA8220, made by 0x798FE0 and 0x846EC0 from the
// library's entry, MotionLibrary/body_overlaps.h; docs/formats/motion.md 4.8): the overlap's state (+4: 0
// the bodies began to overlap, 1 they still do, 2 they've parted; 3 the zone's body was
// deactivated, 0x799F00), its body and the other (+8, +0xC: the library bodies' wrappers, 0xA78BE0).
// The post-frame remakes a zone's reports (0x799780), which the repulsive zones read (0x79D7D0).
namespace LyN::Motion {

class PhysicsBody;

struct OverlapReport {
    u32 state = u32(-1);
    PhysicsBody* body = nullptr;
    PhysicsBody* other = nullptr;
};

}  // namespace LyN::Motion
