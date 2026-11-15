// rabbids::Door's script methods (registration 0x10158460): the state and lock tests the level scripts
// and the area changes ask, the open, the close, the unlock and the locks the sequences run, and the
// scripted break (docs/gpe/doors.md stage 5; docs/gameplay/flow/streaming.md 3, 4).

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

i32 lock(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_Lock (0x10151600 -> 0x101539F0) {m_LockMode}: 1
    auto* d = dynamic_cast<Door*>(instance);
    if (!d) return 0;
    const reflx::View* v = methodParams(p);
    if (v)
        d->scriptLock(v->i32Field("m_LockMode").value_or(0));
    else
        d->scriptLock(-1);  // (no parameters: the scanner's clear only)

    return 1;
}

i32 realLock(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_RealLock (0x10151660 -> 0x10153C20) {m_LockId}: 1 when the door has that lock
    auto* d = dynamic_cast<Door*>(instance);
    const reflx::View* v = methodParams(p);
    if (!d || !v) return 0;

    return d->scriptRealLock(v->u32Field("m_LockId").value_or(0)) ? 1 : 0;
}

i32 doorBreak(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_Break (0x101515A0 -> 0x101537C0) {m_TimeToBreak}: 0
    auto* d = dynamic_cast<Door*>(instance);
    if (!d) return 0;
    const reflx::View* v = methodParams(p);
    d->scriptBreak(v != nullptr, v ? v->f32Field("m_TimeToBreak").value_or(0.0f) : 0.0f);

    return 0;
}

i32 playerTryToOpen(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Test_PlayerTryToOpen (0x10151810 -> 0x10156CE0 -> 0x10155EF0)
    const Door* d = door(instance);
    return d && d->triedToOpen() ? 1 : 0;
}

i32 isLocked(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Test_DoorIsLocked (0x10151720 -> 0x10156BE0 -> 0x10155680)
    const Door* d = door(instance);
    return d && d->locked() ? 1 : 0;
}

i32 isUnlocked(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Test_DoorIsUnlocked (0x101517B0 -> 0x10156C30): !0x10155680
    const Door* d = door(instance);
    return d && !d->locked() ? 1 : 0;
}

i32 unlockFailed(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Test_DoorUnlockFailed (0x101517E0 -> 0x10156C50)
    const Door* d = door(instance);
    return d && d->unlockFailed() ? 1 : 0;
}

// The registration's order (0x10158460), without CallbackPaf and BeforeDestroy_InteractiveTemplate_CB
reflx::zd_Method g_methods[] = {
    {"Exec_OpenDoor", 0, 0, &openDoor},
    {"Exec_CloseDoor", 0, 0, &closeDoor},
    {"Exec_UnlockAll", 0, 0, &unlockAll},
    {"Exec_Lock", 0, 0, &lock},
    {"Exec_RealLock", 0, 0, &realLock},
    {"Test_PlayerTryToOpen", 0, 0, &playerTryToOpen},
    {"Test_DoorIsOpened", 0, 0, &isOpened},
    {"Test_DoorIsOpening", 0, 0, &isOpening},
    {"Test_DoorIsClosed", 0, 0, &isClosed},
    {"Test_DoorIsClosing", 0, 0, &isClosing},
    {"Test_DoorIsLocked", 0, 0, &isLocked},
    {"Test_DoorIsUnlocked", 0, 0, &isUnlocked},
    {"Test_DoorUnlockFailed", 0, 0, &unlockFailed},
    {"Exec_Break", 0, 0, &doorBreak},
};
}  // namespace

void Door::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
