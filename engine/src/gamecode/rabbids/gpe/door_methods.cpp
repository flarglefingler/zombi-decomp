// rabbids::Door's script methods (registration 0x10158460): the state tests the level scripts and the
// area changes ask (docs/gpe/doors.md stage 5; docs/gameplay/flow/streaming.md 4).

#include "rabbids/gpe/door.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

namespace {
const Door* door(ai::Model* instance) { return dynamic_cast<const Door*>(instance); }

i32 isOpened(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Test_DoorIsOpened (0x10151750 -> 0x10156BF0): open (D+0x690 & 4), or its visual not displayed
    // (m_displayVisual, +0x1AC)
    const Door* d = door(instance);
    return d && d->openOrHidden() ? 1 : 0;
}

i32 isOpening(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Test_DoorIsOpening (0x10151780 -> 0x10156C20): D+0x690 & 1
    const Door* d = door(instance);
    return d ? i32(d->flags() & Door::kFlagOpening) : 0;
}

i32 isClosed(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Test_DoorIsClosed (0x101516C0 -> 0x10156BC0): (D+0x690 >> 3) & 1
    const Door* d = door(instance);
    return d ? i32((d->flags() >> 3) & 1) : 0;
}

i32 isClosing(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Test_DoorIsClosing (0x101516F0 -> 0x10156BD0): (D+0x690 >> 1) & 1
    const Door* d = door(instance);
    return d ? i32((d->flags() >> 1) & 1) : 0;
}

reflx::zd_Method g_methods[] = {
    {"Test_DoorIsOpened", 0, 0, &isOpened},
    {"Test_DoorIsOpening", 0, 0, &isOpening},
    {"Test_DoorIsClosed", 0, 0, &isClosed},
    {"Test_DoorIsClosing", 0, 0, &isClosing},
};
}  // namespace

void Door::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
