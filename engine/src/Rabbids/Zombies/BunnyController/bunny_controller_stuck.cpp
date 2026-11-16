// BunnyController's stuck zombie state (9): it lies where it is and plays its map's generics as
// a target comes and goes. docs/gameplay/zombie_types.md 10.

#include <cmath>

#include "Rabbids/Behaviours/behaviour_table.h"
#include "Rabbids/Behaviours/Zombies/behaviour_generic_action.h"
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"
#include "Rabbids/Zombies/BunnyController/bunny_controller.h"
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"

namespace rabbids {

namespace {
// Behaviour 0 (0x100AFA10: the actor's table's (+0x324, 0x1025D300(0)), else 0x10263580) with the
// generic `generic` and the command, until the generic action ends (0x10263860(generic, −1, the
// command, 0, 1, 0))
std::unique_ptr<Behaviour> stuckGeneric(const BunnyActor& actor, i32 generic, const EntityCommand& command) {
    std::unique_ptr<BehaviourGenericAction> b;
    std::unique_ptr<Behaviour> made = actor.behaviourTable().create(0);
    if (auto* g = dynamic_cast<BehaviourGenericAction*>(made.get())) {
        made.release();
        b.reset(g);
    } else {
        b = std::make_unique<BehaviourGenericAction>(0);
    }

    b->configure(generic, -1, command, false, true, 0.0f);
    return b;
}
}  // namespace

void BunnyController::stuckEnter() {
    // 0x100B8D70: entered (+0x159); a stay (the target's actor, vt+0xAC, is asked for and unused);
    // lying still (generic 8), started resumable into +0x58; step 0 (+0x168)
    stuckEntered_ = true;
    commandStay();
    start(stuckGeneric(actor_, 8, command_));
    stuckStep_ = 0;
}

void BunnyController::stuckExit() {
    // 0x100B6A50: the tick sends it back
    stuckEntered_ = false;
}

void BunnyController::stuckUpdate() {
    // 0x100B6080. d: the distance to its target (+0x5C) while the target's actor (vt+0xAC) lives
    // (+0x1B4 > 0), −1 without one
    f32 d = -1.0f;
    if (Entity* t = entityOfRef(target_)) {
        const auto* a = dynamic_cast<const Actor*>(t->actorGet());
        if (!(a && a->health() <= 0.0f)) {
            const core::Vec3 p = actor_.object->posGet(), q = t->object->posGet();
            const f32 x = q.x - p.x, y = q.y - p.y, z = q.z - p.z;
            d = std::sqrt(x * x + y * y + z * z);
        }
    }

    // Each step's generic replaces the last: a stay, then behaviour 0, resumable into +0x58
    const auto play = [this](i32 generic, u32 step) {
        commandStay();
        start(stuckGeneric(actor_, generic, command_));
        stuckStep_ = step;
    };

    switch (stuckStep_) {
        case 0: {
            // 0x100B6080: the fake former survivor ignores detector stimuli. It wakes as soon as
            // DRC application 0xC's inventory reports any cricket bat (item 6) through 0x101F6E30.
            // Other stuck zombies instead wait for a fresh 0x3113 stimulus.
            bool wake = false;
            if (actor_.fakePlayerZombie()) {
                const DRCManager* drc = DRCManager::instance();  // 0x102AABF0(0xC)
                const AppInventory* inventory = drc ? drc->inventory() : nullptr;
                wake = inventory && inventory->countOf(6) > 0;
            } else {
                wake = fresh(0x3113);
            }

            if (wake) play(9, 1);  // waking
            break;
        }
        case 1:
            // Once the wake has ended: its best target (vt+0x28(1, 1)) taken while it lives, waiting
            if (!handle_.null() && !handle_.ended()) return;
            commandStay();
            targetTake(bestTarget(true, true), true);
            start(stuckGeneric(actor_, 10, command_));
            stuckStep_ = 2;

            break;
        case 2:
            // Aggressive within 6 m; with no target, lying still again
            if (0.0f <= d && d < 6.0f)
                play(11, 3);
            else if (d < 0.0f)
                play(8, 0);

            break;
        case 3:
            // Waiting again outside [0, 8] m
            if (!(0.0f <= d && d <= 8.0f)) play(10, 2);
            break;
        default:
            break;
    }
}

}  // namespace rabbids
