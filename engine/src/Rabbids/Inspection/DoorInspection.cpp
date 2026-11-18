// Tools only, not in the original DLL: what the tools read of the doors. Tools::doorsGet fills one DoorState per door
// of the player manager's list: the door's own state, its first four locks, the keypad's code, the sound-field binds
// and the unstick report (docs/gpe/doors.md).
// (Abi/Inspection.h; Inspection/Tools.h is the class they are members of.)

#include "Rabbids/Inspection/Tools.h"

#include <cstdio>

#include "Abi/Inspection.h"
#include "Rabbids/Behaviours/Zombies/ZombiePathMove.h"
#include "Rabbids/Gameplay/Doors/Door.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"

namespace Rabbids::Inspection {

namespace {

// The lock type of a keypad (m_LockType 9, docs/gpe/doors.md 11.1): the door's keypad code is its lock's number.
constexpr i32 kDigicodeLockType = 9;

// How many locks of a door the ABI's DoorState lists (its lockInfo table).
constexpr size_t kDoorLocksListed = 4;

}  // namespace

i32 Tools::doorsGet(DoorState* out, i32 maxCount) {
    const PlayerManager* playerManager = PlayerManager::instance();
    if (!playerManager) return 0;
    i32 count = 0;

    for (const Door* door : playerManager->doors()) {
        if (count >= maxCount) break;
        DoorState& doorState = out[count++];
        doorState.object = door->object;
        doorState.state = door->state();
        doorState.flags = door->flags();
        doorState.angle = door->openAngle();
        doorState.progress = door->progress();
        doorState.direction = door->direction();
        doorState.enabled = door->callback().enabled();
        doorState.locks = i32(door->locks().size());
        doorState.lockedMask = door->lockedMask();
        for (const DoorBlocker& lock : door->locks())
            if (lock.type() == kDigicodeLockType) doorState.keypadCode = lock.digicodeUnlockNumber();
        for (size_t lockIndex = 0; lockIndex < door->locks().size() && lockIndex < kDoorLocksListed; lockIndex++) {
            const DoorBlocker& lock = door->locks()[lockIndex];
            DoorState::Lock& lockInfo = doorState.lockInfo[lockIndex];
            lockInfo.type = lock.type();
            lockInfo.active = lock.active();
            lockInfo.on = lock.on();
            lockInfo.offered = lock.offered();
            lockInfo.enabled = lock.callback().enabled();
            std::snprintf(lockInfo.text, sizeof(lockInfo.text), "%s", lock.callback().text().text().c_str());
            std::snprintf(lockInfo.failText, sizeof(lockInfo.failText), "%s", lock.failText().text().c_str());
        }

        doorState.fieldBind[0] = door->fieldBind(0);
        doorState.fieldBind[1] = door->fieldBind(1);
        doorState.unstickRuns = door->unstickReport().runs;
        doorState.unstickFound = door->unstickReport().found;
        doorState.unstickPlaced = door->unstickReport().placed;
    }

    return count;
}

}  // namespace Rabbids::Inspection
