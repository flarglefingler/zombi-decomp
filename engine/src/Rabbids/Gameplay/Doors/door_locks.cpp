// rabbids::Door's locks as the level scripts drive them (docs/gpe/doors.md 11.1, stage 5): the
// unlock, the locks a sequence switches back on, the tests of a failed unlock and of a try, and what a
// lock's switch asks of its door's other locks.

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/Gameplay/Doors/door.h"
#include "Rabbids/Gameplay/Scanner/scanner_pickable.h"

namespace rabbids {

void Door::scannerClear() {
    // 0x1001B0F0 (the object's rabbids::ScannerPickable), 0x101E0620
    if (ScannerPickable* s = instanceOf<ScannerPickable>(object)) s->typeRefresh();
}

void Door::scriptUnlockAll() {
    // 0x10153CA0
    locksOff();  // 0x10155F40
    scannerClear();
}

void Door::scriptLock(i32 mode) {
    // 0x101539F0: each lock of the mode that the door has (m_Locks' count, D+0x53C) enabled, and
    // switched on when it's off; whatever the mode, the scanner cleared
    auto lock = [this](size_t i) {
        if (m_Locks.size() <= i) return;
        DoorBlocker& l = m_Locks[i];
        l.enableSet(1);  // +0x30
        if (!l.on()) l.useEnd(true);  // 0x1016E110(1)
    };

    switch (mode) {
        case 0:
            lock(2);
            lock(3);
            break;
        case 1:
            lock(4);
            lock(5);
            break;
        case 2:
            lock(0);
            break;
        default:
            break;
    }

    scannerClear();
}

bool Door::scriptRealLock(u32 id) {
    // 0x10153C20
    if (m_Locks.size() <= id) return false;
    DoorBlocker& l = m_Locks[id];
    l.enableSet(1);
    if (!l.on()) l.useEnd(true);
    scannerClear();

    return true;
}

bool Door::unlockFailed() const {
    // 0x10156C50: the counter is a byte (the loop stops at 256 locks)
    for (const DoorBlocker& l : m_Locks)
        if (l.active() && -1.0f < l.callback().timedTextLeft()) return true;  // 0x1016CFE0, cb vt+0xE0
    return false;
}

bool Door::triedToOpen() const {
    // 0x10155EF0
    if (triedToOpen_ != 0) return true;
    for (const DoorBlocker& l : m_Locks)
        if (l.tries() != 0) return true;

    return false;
}

void Door::padlocksSet(bool on) {
    // 0x1016E020
    for (DoorBlocker& l : m_Locks)
        if (l.type() == 3) l.onSet(on);
}

void Door::barricadesSet(bool on) {
    // 0x1016DF50
    for (DoorBlocker& l : m_Locks) {
        if (l.type() != 4) continue;
        if (on)
            l.barricadeShow();  // 0x1016CE60
        else
            l.visualOff();         // (0x1016D5A0's body, inline)
        l.onSet(on);
    }
}

}  // namespace rabbids
