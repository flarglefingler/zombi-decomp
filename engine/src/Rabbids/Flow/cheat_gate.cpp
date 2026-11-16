#include "Rabbids/Flow/cheat_gate.h"

#include "Rabbids/Flow/basic_global.h"
#include "Rabbids/UserInterface/Menus/Developer/debug_input.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

namespace {
const CheatModes* modes() {
    const Universe* universe = Universe::instance();
    return universe ? &universe->cheats() : nullptr;
}
}  // namespace

bool cheatProtected(const Puppet* firstPerson) {
    // 0x101242B0: the flag, else player 0's first-person puppet ignoring pafs (0x10273FC0)
    const CheatModes* c = modes();
    if (c && c->god) return true;
    return firstPerson && firstPerson->pafImmune();
}

bool cheatBuddha() {
    const CheatModes* c = modes();
    return c && c->buddha;
}

bool cheatSpared(const Puppet* firstPerson) { return cheatProtected(firstPerson) || cheatBuddha(); }

bool cheatAmmoUnlimited() {
    // (DAT_10379DEC != 0 && [DAT_10379DEC + 0x40] != 0) && [DAT_10379E8C + 0x1070]
    const CheatModes* c = modes();
    return c && c->ammoUnlimited && BasicGlobal::instance();
}

bool cheatStaminaUnlimited() {
    const CheatModes* c = modes();
    return c && c->staminaUnlimited;
}

bool cheatFly() {
    const CheatModes* c = modes();
    return c && c->fly;
}

bool cheatFlyHeld(const PlayerManager* controller) {
    // 0x100DD180: the pad's slot isn't -1 ([I] always on PC, as the other pad tests) and the binding of
    // action 1 (the controller's +0x30) is held; then 0x101242A0
    if (!controller || !cheatFly()) return false;

    // (the host's key stands for LB + RB on a keyboard: T346 (10))
    return controller->held(1) || DebugInput::pressed(DebugInput::kFlyCombo);
}

}  // namespace rabbids
