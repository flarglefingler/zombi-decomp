#pragma once

#include "MotionLibrary/Collision/contact.h"

// The mesh routines' internal-edge fix (the tail of 0x91B920 and 0x91F5C0, when the pair's +0x88
// switch is set, which it always is): for each coplanar patch the contacts touch, in the order they
// first appear, the deepest contact's normal (the least separation, the first of equals) is the
// patch's; every contact of the patch whose normal differs from it by more than 0.001 in a
// component is replaced by the last contact (the count dropping by one) and the slot checked again.
namespace LyN::MotionLibrary {

void filterPatches(Contact* contacts, u32& count);

}  // namespace LyN::MotionLibrary
