// rabbids::Door's script methods (registration 0x10158460): the state tests the level scripts and the
// area changes ask, the open, the close and the unlock the streaming sequences run (docs/gpe/doors.md
// stage 5; docs/gameplay/flow/streaming.md 3, 4).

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

i32 openDoor(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_OpenDoor (0x10151630 -> 0x10153B50) {m_playerID, m_ForceAction, m_OpenClockwise}: 0
    auto* d = dynamic_cast<Door*>(instance);
    const reflx::View* v = methodParams(p);
    if (d && v)
        d->scriptOpen(v->i32Field("m_playerID").value_or(0), v->boolField("m_ForceAction").value_or(false),
                      v->i32Field("m_OpenClockwise").value_or(0));
    return 0;
}

i32 closeDoor(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_CloseDoor (0x101515D0 -> 0x10153930) {m_playerID, ...}: the player's slot tested (0x102DBCF0,
    // its result unread), the fast close off (D+0x6A5) and event 7 posted; 0
    auto* d = dynamic_cast<Door*>(instance);
    if (d && methodParams(p)) d->closeFast(false);
    return 0;
}

i32 unlockAll(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Exec_UnlockAll (0x10151690 -> 0x10153CA0): 1
    if (auto* d = dynamic_cast<Door*>(instance)) d->scriptUnlockAll();
    return 1;
}

reflx::zd_Method g_methods[] = {
    {"Exec_OpenDoor", 0, 0, &openDoor},
    {"Exec_CloseDoor", 0, 0, &closeDoor},
    {"Exec_UnlockAll", 0, 0, &unlockAll},
    {"Test_DoorIsOpened", 0, 0, &isOpened},
    {"Test_DoorIsOpening", 0, 0, &isOpening},
    {"Test_DoorIsClosed", 0, 0, &isClosed},
    {"Test_DoorIsClosing", 0, 0, &isClosing},
};
}  // namespace

void Door::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
